/*
 * templates.h: the rules of [temp] that make specializations: argument
 * deduction ([temp.deduct]), substitution ([temp.inst], over the
 * pattern's sema nodes) and instantiation (doc/PLAN-sema.md, "Templates").
 *
 * A template is analysed once into its pattern: a declaration whose
 * types and expressions may be dependent ([temp.dep]).  A specialization
 * is made by substituting its arguments for the parameters in the
 * pattern: each dependent node is rebuilt by the rule that built it, on
 * the substituted operands; a node that does not depend is copied (its
 * local names renamed to the instantiation's).
 */
#pragma once

namespace cplusplus::sema
{

/* [temp.deduct]/1: the arguments deduced so far for a template's
   parameters, by index (none: not deduced yet) */
/* [temp.names]: the template-arguments of a template-argument-list, in
   order */
void template_argument_items(SyntaxElement list,
                             ScratchFrame<SyntaxElement> *written);

class Substitution;

/* a substitution's result: none, invalid with the arguments
   ([temp.deduct]/8, nothing reported); a failure, reported, of what it
   instantiated */
template <class T> using Substituted = Analysed<Optional<T>>;

/* [temp.arg]: what a substituted template-argument is made for */
enum class ArgumentMatching : uint8_t {
    /* a parameter that is known: a value is converted to its type */
    Matched,
    /* a dependent name's or call's, whose template is not known yet: a value
       stays the expression written, which each candidate converts */
    AwaitingCandidate,
};

/* what substituting an expression by a rule of its kind gave: the expression
   made, a failure, or neither, its substituted operands making it (built in
   place: a temporary at each of of_kind's returns is stack that every level
   of a recursive instantiation pays) */
class SubstitutedByKind
{
  public:
    template <class Made>
        requires std::is_convertible_v<Made, Analysed<Expression>>
    // NOLINTNEXTLINE(google-explicit-constructor): a rule returns what it made
    SubstitutedByKind(const Made &made) : result(made)
    {
    }
    static SubstitutedByKind from_operands()
    {
        SubstitutedByKind made(Failed{});
        made.operands = true;
        return made;
    }
    bool of_operands() const
    {
        return operands;
    }
    const Analysed<Expression> &made() const
    {
        VCHECK(!operands);
        return result;
    }

  private:
    Analysed<Expression> result;
    bool operands = false;
};

/* the template arguments a substitution reads: a specialization's, read
   from its table at each use (specializations made during the
   substitution grow it), or a copy of the operation's own (a scratch
   frame moves as frames above it grow) */
class SubstitutedArguments
{
  public:
    SubstitutedArguments() = default;
    explicit SubstitutedArguments(Specialization stored) : stored(stored)
    {
    }
    explicit SubstitutedArguments(CheckedSpan<const TemplateArgument> local)
    {
        for (const TemplateArgument &argument : local)
            copied.append(argument);
    }
    TemplateArgument operator[](uint32_t i) const
    {
        if (stored)
            return stored->argument(i);
        return copied[i];
    }
    uint32_t size() const
    {
        if (stored)
            return stored->argument_count();
        return copied.size();
    }

  private:
    Optional<Specialization> stored;
    OwnedArray<TemplateArgument> copied;
};

struct Deduced {
    TemplateArgument argument;
    bool found = false;
    /* [temp.arg.explicit]/7: specified, not deduced: an argument is
       converted to its parameter's type ([temp.deduct.call]/4) */
    bool explicit_ = false;
    /* [temp.arg.explicit]/9: of a specified pack that deduction extended, its
       specified elements */
    uint32_t specified = 0;
    /* [temp.deduct.type]/17: the value of an array's bound, of any
       integral type */
    bool bound_value = false;
    /* the type of an array's bound, std::size_t ([temp.deduct.type]/13):
       any other type deduced for it is the one */
    bool of_bound = false;
};

class TemplateRules;

/* [temp.deduct.type]/9: the packs the pattern of one expansion names while
   it is matched against its elements, one after another: in `deduced`,
   each stands for its element of the moment, and finish() makes them the
   packs of all (false: not what was deduced before) */
class PackDeduction
{
  public:
    PackDeduction(TemplateRules &rules, const TemplateArgument &pattern,
                  ScratchFrame<Deduced> &deduced);
    PackDeduction(const PackDeduction &) = delete;
    PackDeduction &operator=(const PackDeduction &) = delete;
    void begin_element();
    /* (`expansion`: the element of A is one, in partial ordering) */
    void end_element(bool expansion);
    [[nodiscard]] bool finish();
    /* the elements are the aggregate deduction candidate's trailing pack */
    bool trailing_of_aggregate = false;

  private:
    Optional<Specialization> before(uint32_t j) const;
    TemplateRules &rules;
    ScratchFrame<Deduced> &deduced;
    /* the packs' parameters, and what was deduced or specified for each */
    OwnedArray<uint16_t> indices;
    OwnedArray<Deduced> earlier;
    /* element by element, one for each pack */
    OwnedArray<TemplateArgument> elements;
    uint32_t count = 0;
    bool undeduced = false;
};

/* [temp.constr.atomic]/3: each atomic constraint of `e` whose type no
   argument decides is bool (constraints.cpp) */
Checked atomic_constraints_bool(Context &context, Expression e);

/* which of a template's obligations a use of it asks: the declaration's
   own, and those of the default arguments it uses (`defaults`, by
   parameter) */
struct ObligationsAsked {
    bool declared = true;
    CheckedSpan<const bool> defaults;
};

/* [temp.over.link]/7: what two function templates of one name compare,
   besides their heads' parameters */
struct FunctionSignature {
    Type returns;
    ParameterList parameters;
    TemplateConstraints constraints;
};

/* [class.derived]/2: a base of an instantiated class, not added yet */
struct InstantiatedBase {
    Class base;
    MemberAccess access = MemberAccess::Public;
    Location where;
    bool virtual_ = false;
};

/* [dcl.fct.spec]/4: an instantiated explicit-specifier: `condition` when it
   depends on a template parameter still */
struct InstantiatedExplicit {
    bool always = false;
    Optional<Expression> condition = none_value;
};

class TemplateRules
{
    friend struct PartialOrder;
    friend class PackDeduction;
    friend class ClassDeduction;
    friend class LambdaRules;
    friend class Substitution;
    friend class DependentBaseLookup;

  public:
    explicit TemplateRules(Context &context) : context(context)
    {
    }
    /* whether an instantiated class's friend declaration defines `function` */
    static bool defined_by_friend(Function function);
    static uint32_t heads_around(Scope members);
    /* where the call is, for a note */
    Optional<Location> called_at;
    /* [over.best.ics]/4: the arguments of the call deduced for may convert by
       a user-defined conversion */
    bool converts_by_user = true;
    /* [temp.deduct.call]: the specialization of the function template
       `of` a call of `arguments` names, its arguments deduced and
       substituted into its declaration (none: deduction or substitution
       fails, [temp.deduct]/8: not a candidate) */
    Analysed<Optional<Function>>
    call_candidate(Template of, const ScratchFrame<Expression> &arguments,
                   CheckedSpan<const TemplateArgument> specified = {});
    /* [temp.arg.explicit]: call_candidate of explicit arguments kept as
       written (a dependent call's, an overload set's): each template
       converts them to its own parameters ([temp.deduct]/2: one that
       cannot is no candidate); the call is at `at` */
    Analysed<Optional<Function>>
    written_candidate(Template of, const ScratchFrame<Expression> &arguments,
                      CheckedSpan<const TemplateArgument> written, Location at);
    /* [temp.deduct.conv]: the specialization of the conversion function
       template `of` that converts to `to` */
    Analysed<Optional<Function>> conversion_candidate(Template of, Type to);
    /* [temp.deduct.partial]/3.2: `a` is more specialized than `b`, two
       conversion function templates, compared by their return types */
    bool more_specialized_conversion(Template a, Template b);
    /* [temp.expl.spec]/3: for an explicit specialization written in a class
       template, constraints its parameters decide are left to each of its
       specializations; whether the last specialization's were */
    bool constraints_later = false;
    bool constraints_undecided = false;
    /* specialization_anew(): an argument of the call does not convert to a
       parameter's type, which is no failure of the template's arguments */
    bool argument_unconverted = false;
    /* [temp.deduct.decl]: whether `of`'s arguments are deduced, into
       `deduced`, from a declaration of these types that names one of its
       specializations.  (nothing is made: one they are not deduced for is not
       the template named) */
    bool deduced_from_declaration(Template of, Optional<Type> returns,
                                  ParameterList declared,
                                  CheckedSpan<const TemplateArgument> specified,
                                  ScratchFrame<Deduced> &deduced);
    /* [temp.deduct.decl]/1: the specialization of `of` a declaration of
       return type `returns` and parameters `declared` names, its
       arguments deduced from the declaration's types (none: no match; no
       `returns`: of any return type) */
    Analysed<Optional<Function>>
    declared_specialization(Template of, Optional<Type> returns,
                            ParameterList declared,
                            CheckedSpan<const TemplateArgument> specified,
                            Optional<SpecializationDeclared> own = {});
    /* [temp.deduct.funcaddr]/1: the specialization of `of` whose type is
       `target`'s, "using the function template's type as P and the
       specified type as A" (no target: of the arguments specified alone,
       [over.over]); `written`: the explicit arguments as written,
       converted for `of` */
    Analysed<Optional<Function>>
    addressed_specialization(Template of, Optional<FunctionType> target,
                             CheckedSpan<const TemplateArgument> written,
                             Location at);
    /* [class.base.init]: a pattern's mem-initializer instantiated */
    Checked instantiate_initializer(Substitution &substitution, Function used,
                                    MemberInitializer initializer,
                                    OwnedArray<Declaration> &initialized,
                                    OwnedArray<Expression> &values);
    Checked initialize_subobject(Substitution &substitution, Function used,
                                 Declaration target, Expression initializer,
                                 OwnedArray<Declaration> &initialized,
                                 OwnedArray<Expression> &values);
    /* [temp.inst]/4: a specialization of a function template is defined
       when it is used (odr-used, or needed for a constant): its body
       instantiated, once */
    Checked define(Function used);
    /* [temp.expl.spec]/2: the explicit specialization a class template
       keeps that `made`, of one of its specializations' member template,
       is defined by */
    Optional<Function> class_scope_specialization(Specialization made);
    Checked defaulted_validly(Function used);
    bool kept_arguments(Template sibling, Function kept,
                        ScratchFrame<TemplateArgument> &given);
    bool kept_constraints_hold(Template sibling, Function kept);
    bool class_decides(Expression constraint, Template of,
                       CheckedSpan<const TemplateArgument> arguments);
    Optional<Function> constrained_friend(Class made, Function function,
                                          FunctionParameters parameters);
    /* [temp.class.spec.match]/1: the partial specialization that `of`'s
       specialization for `arguments`, needed at `at`, is instantiated from
       (none: the primary), its deduced arguments */
    Analysed<Optional<Template>>
    instantiated_from(Template of,
                      CheckedSpan<const TemplateArgument> arguments,
                      Location at, OwnedArray<TemplateArgument> &deduced);
    bool specialized_for(Substitution &substitution, Template kept,
                         CheckedSpan<const TemplateArgument> arguments);
    /* ... of `member`, a class or variable template, two of which the
       class's arguments in `substitution` make the same */
    Checked specialized_once(Substitution &substitution, Template member);
    /* whether `used` is a member template's specialization named in the
       class template the member is of */
    static bool of_class_pattern(Function used);
    /* ... one of whose class or an enclosing one's parameters is a pack */
    bool of_class_with_packs(Function used);
    /* `used`, a function to instantiate at the end of the unit */
    void define_later(Function used, Location at);
    void define_kept_members(Class made);
    void use_compared(Function comparison, Location at);
    /* [class.mem]/10: the default member initializer of a specialization's
       member, used by an initialization: made now from the template's */
    Checked member_initializer(DataMember member);
    Checked member_initializer(Substitution &substitution, DataMember member);
    /* ... or at the end of the translation unit (define_used); used
       `at`, which an ill-formed definition's note names */
    Checked use(Function used, Location at);
    /* ... called by an expression: of a default member initializer or a
       default argument, when that is used */
    Checked use_called(Function used, Location at);
    /* [class.mem]/10, [dcl.fct.default]/9: `value`, a default member
       initializer or a default argument, is used: so is what it calls */
    void use_default(Expression value);
    Checked define_at(Function used, Location at);
    /* whether one more instantiation may nest in those being made, asked
       at `at` before `instantiation_depth` is counted up.  [temp.inst]/16:
       "an implementation-defined quantity" limits the depth; as clang,
       -ftemplate-depth=N allows one level past N */
    Checked may_nest(Location at);
    /* "in instantiation of ... requested here", of a function `used` */
    void note_requested(Declaration used, Location at);
    /* ... that substituting the arguments `deduced` for a call gave errors
       since there were `errors` */
    void note_substituting(Template of, const ScratchFrame<Deduced> &deduced,
                           uint32_t errors);
    /* `at_end`: of the translation unit, where what is used and still has
       no definition is an error; before it, the definitions that can be
       made are */
    void define_used(bool at_end = true);
    /* -fno-check-uninstantiated-templates: the body of `pattern` that
       waited, analysed now; and those `used` is instantiated from */
    void analyse_waiting(Function pattern);
    void analyse_waiting_origins(Function used);
    /* [temp.inst]/11: the destructors and virtual functions of the class template
       specializations the program makes objects of */
    void define_constructed_members(uint32_t &next);
    /* ... one of them, `at` where an object is made */
    void define_constructed_member(Function member, Location at);
    using ClassesMet = IndexSet<DeclarationIndex>;
    void define_construction_tables(Class of, Location at, ClassesMet &defined);
    /* [temp.inst]/3: a static data member of a class template
       specialization likewise: its initializer instantiated, and the
       bound its type has from it */
    Checked define(Variable used);
    /* [temp.inst]/3: a scoped member enumeration's enumerator-list, where
       it is named */
    Checked define(Enumeration used);
    /* a variable's name in an expression: [temp.inst]/3, its definition is
       instantiated when it is used so as to require it (odr-used, a
       constant's, or for the bound of its type) */
    Checked variable_named(Variable named, Location at);
    void odr_use(Variable named, Location at);
    bool evaluated_here();
    void define_later(Variable used);
    void use_of_default(Variable used, Location at);
    /* [except.spec]/13, [temp.inst]/15: the exception specification of
       `used` is needed: a specialization's is instantiated, once */
    Checked exception_needed(Function used);
    /* [ext:gnu_attributes]: the enable_if conditions of `used`, a
       specialization or a member of one, from its pattern's */
    Checked instantiate_conditions(Function used);
    /* [temp.spec]/4, [temp.inst]/2: the specialization of the class
       template `of` for `arguments`, its definition instantiated */
    Analysed<Class>
    class_specialization(Template of,
                         CheckedSpan<const TemplateArgument> arguments,
                         Location at);
    /* [temp.names]/8: whether the concept `concept_` is satisfied by
       `arguments` */
    Analysed<Satisfaction>
    concept_satisfied(Template concept_,
                      CheckedSpan<const TemplateArgument> arguments,
                      Location at);
    /* whether clang explains why the static_assert condition `failed` is
       false by performing an assignment again: of its conjuncts the first
       false one is a concept-id false by one */
    bool explained_by_assignment(Expression failed);
    /* [impl.clang]: the notes that say why a constraint is not satisfied
       (constraint-explanation.cpp) */
    Expression concept_value(Location at, Satisfaction found, Template concept_,
                             CheckedSpan<const TemplateArgument> arguments);
    /* the concept-id whose value, false, `value` is */
    Optional<Specialization> unmet_concept(Expression value) const;
    Specialization concept_id(Template concept_,
                              CheckedSpan<const TemplateArgument> arguments);
    /* (`written`: the concept-id as it is spelled, or nothing) */
    void explain_concept(Specialization asked, Location at, const char *because,
                         std::string_view written = {});
    void explain_constraint(Expression constraint, Template of,
                            Specialization arguments);
    void append_compared(DiagnosticText &out, Expression e);
    /* clang's errors of the assignments recorded from `start` on
       (context.constraint_failures.assignments), forgotten then */
    void explain_assignments(uint32_t start);
    /* [temp.names]/7: "the associated constraints ([temp.constr.decl])
       of the constrained template shall be satisfied
       ([temp.constr.constr])", of a non-function template's
       simple-template-id with non-dependent arguments (`arguments` in
       storage the evaluation cannot move: not a scratch frame) */
    Checked constraints_hold(Template of,
                             CheckedSpan<const TemplateArgument> arguments,
                             Location at);
    /* ... whether they are, asked by a substitution that may fail */
    Analysed<bool>
    satisfies_constraints(Template of,
                          CheckedSpan<const TemplateArgument> arguments,
                          Location at);
    /* [temp.alias]/2, [temp.deduct]/8: whether what the alias template's
       defining-type-id requires of its arguments (its obligations) is valid
       with `arguments`; true while one is dependent */
    Analysed<bool>
    alias_obligations_hold(Template of,
                           CheckedSpan<const TemplateArgument> arguments,
                           Location at);
    /* ... those of the default argument of parameter `parameter` of `of`,
       whose earlier arguments are `earlier` */
    Analysed<bool>
    default_obligations_hold(Template of, uint32_t parameter,
                             CheckedSpan<const TemplateArgument> earlier);
    /* ... those `asked` of `of`'s, with `arguments` */
    Analysed<bool>
    obligations_of_use(Template of,
                       CheckedSpan<const TemplateArgument> arguments,
                       Location at, ObligationsAsked asked);
    /* ... and of the template `from` by a substitution already made */
    Analysed<bool> obligations_valid(Template from, Substitution &substitution,
                                     ObligationsAsked asked);
    /* ... of a template template-parameter's template-id */
    Checked
    parameter_constraints_hold(Template parameter,
                               const ScratchFrame<TemplateArgument> &arguments,
                               Location at);
    /* [temp.constr.decl]/3: whether the instantiated member or friend `f`
       satisfies the trailing requires-clause it was declared with (asked
       once; a pattern's is each instantiation's) */
    Analysed<bool> satisfies(Function f, Location at);
    /* [special]/6: whether the special member of `made` instantiated from
       `pattern` is eligible as far as constraints say: satisfied, and no
       other of the same parameters is satisfied and more constrained */
    Analysed<bool> eligible_member(Substitution &substitution,
                                   Function pattern);
    Checked destructor_selected(Substitution &substitution, Class pattern,
                                Class made, Location at);
    /* [temp.over.link]/6: a template's constraints, the arguments of the
       class template specializations it is a member of in them */
    TemplateConstraints enclosed_constraints(Template of);
    /* [temp.constr.constr]: whether `constraint`, of the template
       `of`, is satisfied by `arguments`; `within` the member template of a
       class specialization whose enclosing arguments its partial
       specialization's constraint names ([temp.spec.partial.member]) */
    Analysed<Satisfaction>
    constraint_satisfied(Expression constraint, Template of,
                         CheckedSpan<const TemplateArgument> arguments,
                         Location at, Optional<Template> within = none_value);
    /* [temp.inst]/7: the specialization of the variable template `of` */
    Analysed<Variable>
    variable_specialization(Template of,
                            CheckedSpan<const TemplateArgument> arguments,
                            Location at);
    Analysed<Variable> instantiate_variable(
        Template of, CheckedSpan<const TemplateArgument> written, Location at);
    /* [temp.spec]/4: the specialization for `arguments`, declared (none:
       a type invalid with them, [temp.deduct]/8) */
    Analysed<Optional<Function>>
    function_specialization(Template of,
                            CheckedSpan<const TemplateArgument> arguments,
                            Optional<SpecializationDeclared> own = {});
    /* [over.oper]/7: that of an operator function's template */
    Checked operator_specialization(Function made);
    void note_class_requested(Class made);
    /* its initializer checked and kept, or its default-initialization
       ([dcl.init]/12) */
    Checked initialized(Variable made, Expression value, Location at);
    Checked default_initialized(Variable made, Location at);
    /* [temp.inst]/2: a class template specialization's definition, made
       where the program needs the class complete: of `type`'s class (or
       its arrays' element's; which classes a conversion inspects is
       ConversionSequenceRules::complete_inspected's to decide) */
    Checked complete(Type type);
    /* (`at`: where the program needs it, for an error of no other
       place) */
    Checked complete(Type type, Location at)
    {
        needed_at = at;
        return complete(type);
    }
    Checked complete(Class c);
    /* OPTIMIZATION: PendingMembers: the members of a specialization that wait
       for a lookup of their name, those of this one, or all */
    void declare_waiting(Class made, Name name);
    void declare_waiting(Class made);
    /* [over.match.class.deduct]/1 (class-deduction.cpp): whether the
       constructor that `guide` is of, and its obligations, hold with
       `arguments`; `given`, the arguments that are no defaults */
    Analysed<bool> guide_holds(Template guide,
                               CheckedSpan<const TemplateArgument> arguments,
                               const ScratchFrame<Deduced> &deduced);

    /* [temp.param]/12, [temp.deduct]/5: `of`'s parameter `i`'s default
       argument with `earlier`, the arguments before it, substituted into
       it (none: no default; a failure: invalid with them) */
    Analysed<Optional<TemplateArgument>>
    default_argument(Template of, uint32_t i,
                     CheckedSpan<const TemplateArgument> earlier);
    /* the argument of `of`'s parameter `i`: the deduced one, for a pack none
       were deduced for no elements, else the default argument */
    Analysed<Optional<TemplateArgument>>
    argument_found(Template of, uint32_t i, const Deduced &deduced,
                   CheckedSpan<const TemplateArgument> earlier);
    /* [temp.inst]/2: a default argument `pattern` of `used`, a
       specialization's or a class specialization's member's, substituted
       where a call uses it */
    /* (`place`: the parameter's from the last, 1 the last) */
    Analysed<Expression> function_default_argument(Function used,
                                                   uint32_t place,
                                                   Expression pattern);
    /* [temp.dep.type]/9: whether `of` with `arguments` is a dependent type:
       one of them is, or it is "a nested class or enumeration that is a
       dependent member of the current instantiation" */
    bool is_dependent(Template of,
                      const ScratchFrame<TemplateArgument> &arguments) const;
    /* [ext:clang_builtin_templates]: the type the builtin template `of`'s
       template-id with `given` is (builtin-templates.cpp) */
    Analysed<Type> builtin_template_type(BuiltinTemplate which, Template of,
                                         ScratchFrame<TemplateArgument> &given,
                                         Location at);
    bool dedup_elements(SpecializationIndex written,
                        OwnedArray<TemplateArgument> &out) const;
    Analysed<Type> builtin_common_type(ScratchFrame<TemplateArgument> &given,
                                       Location at);
    Analysed<Optional<Type>> common_type_pair(Template common, Type a, Type b,
                                              Location at);
    Analysed<Optional<Type>>
    applied_template(Template of, CheckedSpan<const Type> types, Location at);
    Analysed<uint64_t> builtin_count(Type type, TemplateArgument argument,
                                     Location at);
    bool loses_pack(Type aliased,
                    CheckedSpan<const TemplateArgument> arguments);
    /* [temp.alias]/2: the type the alias template `of`'s template-id
       with `arguments` is (none: invalid with them), and in `alias` the
       alignment a typedef-name gave it ([impl.clang]: kept); a member of a
       class template with `of_class`, that template's arguments, when they
       are of no specialization yet (a deduction guide's) */
    Substituted<Type>
    aliased_type(Template of, CheckedSpan<const TemplateArgument> arguments,
                 Location at, Optional<AliasAlignment &> alias = {},
                 Optional<Specialization> of_class = {});
    /* [temp.dep.type]/1, /9.6: `of`'s simple-template-id with dependent
       `arguments`: the current instantiation when they are its own
       parameters in order, else a dependent type */
    Type dependent_class(Template of,
                         CheckedSpan<const TemplateArgument> arguments);
    /* [temp.dep.type]/1, [temp.class.spec]/8.3: `arguments` are the
       `count` parameters of `depth` themselves, in order */
    /* [temp.mem.func]/1 (member-definition.cpp) */
    Optional<Class> defined_class(Type named);
    bool constrained_as_written(Template of);
    bool defined_within(Declaration pattern);
    /* [temp.class.spec]/9.2: `partial` matches all that `of`, its primary
       template, does (partial-specialization.cpp) */
    Analysed<bool> general_as_primary(Template of, Template partial);
    bool own_arguments(uint16_t of_depth, uint32_t count,
                       CheckedSpan<const TemplateArgument> arguments) const;
    /* [temp.func.order]: `a` at least as specialized as `b`, for a call
       of `count` arguments */
    bool type_as_specialized(Type argument, Type p,
                             ScratchFrame<Deduced> &deduced);
    bool used_without_value(CheckedSpan<const Type> compared,
                            const ScratchFrame<Deduced> &deduced) const;
    bool at_least_as_specialized(Template a, Template b, uint32_t count,
                                 bool reversed = false);
    /* [temp.func.order]/3: the types ordering compares, a member's object
       parameter first when `with_object`, as `other`'s first parameter has
       it */
    void ordered_parameters(Template of, Template other, bool with_object,
                            bool reversed, ScratchFrame<Type> &types);
    /* [temp.func.order]/6: `a` is more constrained than `b`, whose template
       parameters and function parameter types are the same */
    bool more_constrained_alike(Template a, Template b, uint32_t count,
                                bool reversed);
    /* [temp.deduct.type]/8 (partial-specialization.cpp) */
    static void deducible(const Context &context, Type type, uint16_t depth,
                          OwnedArray<bool> &used);
    /* [temp.over.link]/5 (equivalence.cpp) */
    Equivalence equivalent(Type a, Type b);
    Equivalence equivalent(Expression a, Expression b);
    /* [temp.over.link]/7: two function templates */
    /* (`returns` false: as a member a using-declaration's hides,
       [namespace.udecl]/14, whatever it returns) */
    Equivalence equivalent(Template a, Template b, bool returns = true);
    /* [temp.over.link]/6-/7, of a function template's signature, a
       declaration's or one being declared */
    Equivalence equivalent(const FunctionSignature &a,
                           const FunctionSignature &b);
    Equivalence equivalent(const TemplateConstraints &a,
                           const TemplateConstraints &b);
    Equivalence equivalent(Optional<Expression> a, Optional<Expression> b);
    Equivalence equivalent(TemplateArgument a, TemplateArgument b);
    /* [temp.over.link]/6: two template parameter lists */
    Equivalence equivalent(TemplateParameter a, TemplateParameter b);
    Equivalence equivalent_parameters(Template a, Template b);
    /* [temp.func.order]/2: whether the function template `a` is more
       specialized than `b` for a call of `count` arguments: by its types,
       then by its constraints */
    /* (whole_type: for no call; [temp.deduct.partial]/3.3: "In other
       contexts the function template's function type is used", the return
       types compared too) */
    static constexpr uint32_t whole_type = UINT32_MAX;
    /* (`reversed`: one of the two is a synthesized candidate with reversed
       order of parameters, [over.match.oper]/3.4) */
    bool more_specialized(Template a, Template b, uint32_t count,
                          bool reversed = false);

    /* [impl.clang]: the simple-template-id the defining-type-id of an alias
       template is, for the specialization `named` (an AliasNamed type's):
       its arguments that are expressions with the parameters replaced and
       not evaluated (none: another type-id) */
    Optional<Specialization> alias_as_written(Specialization named,
                                              Location at);
    /* ... each type `type` is made of that names one, recorded
       (Context::types_by_alias); false: none does */
    bool record_aliases(Type type, Location at);
    /* [temp.mem]/1: `of` a member template of a class template's
       specialization, or of its member class: the class's arguments, and
       those of the ones around it, added to `substitution` (false: of no
       such class) */
    bool enclose(Template of, Substitution &substitution);
    /* ... of a closure type in a template's instantiation: the arguments of
       the templates it is in, and its captures (closure-type.cpp) */
    bool enclose(Closure closure, Substitution &substitution);
    /* the same of a class: its own arguments, when it is a
       specialization, and those of the classes around it */
    bool enclose(Class made, Substitution &substitution);
    bool enclose_local(Class made, Substitution &substitution);
    /* [class.local]: the class of an instantiation's body made from
       `pattern`, one of its template's */
    Analysed<Class> local_class(Substitution &substitution, Class pattern);
    /* [temp.dep.type]/9: an enumeration of a template's body, another type in
       each instantiation, made again when the instantiation names it */
    Checked local_enumeration(Substitution &substitution, Enumeration pattern);
    /* the member template of the class template `of`, a member template
       of a specialization, is instantiated from (else `of`): its
       constraints and partial specializations are that one's */
    static Template origin(Template of);
    /* [temp.deduct]/8: what names the members that `of`, substituted into,
       does */
    Context::UsedBy substituted_use(Template of) const;
    /* friend-template.cpp */
    Checked instantiate_friend_template(Substitution &substitution,
                                        Template friend_, Class made);

    /* template-arguments.cpp, template-template.cpp */
    Analysed<Type> placeholder_argument_type(Type type, Expression value,
                                             Location at);
    Substituted<Type>
    parameter_type(Template of, uint32_t i,
                   CheckedSpan<const TemplateArgument> earlier, Location at,
                   Optional<uint32_t> element = none_value);
    /* [temp.param]/17: how many elements parameter `i`'s expansion has (a
       pack whose type names packs of an enclosing template; none: it is no
       such pack, or they have no arguments yet) */
    Analysed<Optional<uint32_t>>
    expanded_length(Template of, uint32_t i, Location at,
                    CheckedSpan<const TemplateArgument> earlier = {});
    /* [temp.arg.explicit]/4: the parameter the `i`th argument of a
       template-id is for: a pack takes the rest, one of a known length as
       many as that */
    Analysed<uint32_t> parameter_of_argument(Template of, uint32_t i,
                                             Location at);
    /* non-type-arguments.cpp */
    Analysed<TemplateArgument> non_type_argument(Type type, Expression value,
                                                 Location at);
    Checked dependent_value_converts(Type type, Expression value, Location at);
    Expression argument_expression(const TemplateArgument &argument,
                                   Location at);
    Checked structural(Type type, Location at, StructuralPlace place = {});
    Checked designated(ConstantAddress address, Type type, Location at);
    bool designates_templated_local(ConstantAddress address) const;
    Analysed<Variable> parameter_object(Type type, uint32_t block,
                                        Expression value, Location at);
    Substituted<TemplateArgument>
    matched_argument(Template of, uint32_t i, TemplateArgument argument,
                     CheckedSpan<const TemplateArgument> earlier, Location at,
                     Optional<uint32_t> element = none_value);
    /* a non-type argument converted to a parameter's `type` (none: it is no
       converted constant expression of it) */
    Substituted<TemplateArgument> converted_argument(TemplateArgument argument,
                                                     Type type, Location at);
    /* [temp.arg.explicit]/3: a template-id's arguments `made`, read before
       their template was known, converted to `of`'s first parameters
       (false: they are none of its) */
    Analysed<bool> matched_leading(Template of,
                                   CheckedSpan<const TemplateArgument> given,
                                   ScratchFrame<TemplateArgument> &made,
                                   Location at);
    Analysed<bool> arranged(Template of, ScratchFrame<TemplateArgument> &made,
                            Location at);
    Analysed<bool> defaulted(Template of, ScratchFrame<TemplateArgument> &made);
    /* template-template.cpp */
    /* what the parameters of a template template-parameter are written
       with: the template it is a parameter of, the arguments before it, and
       which element of its pack's expansion ([temp.param]/17) */
    struct ParameterOuter {
        Optional<Template> of;
        CheckedSpan<const TemplateArgument> earlier;
        Optional<uint32_t> element;
    };
    /* the arguments a template template-argument is given */
    struct MatchedArguments {
        MatchedArguments(Scratch &scratch, ParameterOuter p, ParameterOuter a)
            : given(scratch), of_parameter(p), of_argument(a)
        {
        }
        ScratchFrame<TemplateArgument> given;
        ParameterOuter of_parameter, of_argument;
        /* of the pack that takes the rest */
        Optional<uint32_t> element;
    };
    /* [temp.arg.template]/3: `a` matches `p` (an error of the first
       parameter that does not) */
    Checked template_matches(Template p, Template a, Location at,
                             ParameterOuter of_parameter,
                             ParameterOuter of_argument);
    Substituted<Type> matched_type(const TemplateParameter &parameter,
                                   const ParameterOuter &outer, Location at);
    TemplateArgument named_parameter(const TemplateParameter &mine, Type type);
    Analysed<TemplateArgument> matched_non_type(const TemplateParameter &mine,
                                                Template a, uint32_t i,
                                                const MatchedArguments &matched,
                                                Location at);
    Analysed<InstantiatedExplicit> explicit_of(Substitution &substitution,
                                               Function pattern);
    void make_explicit(Function made, InstantiatedExplicit as);
    /* [temp.explicit]/7: what an explicit instantiation at `at` names has
       no definition */
    void undefined_instantiation(Declaration entity, Location at);
    /* [dcl.fct.spec]/4: `made` is explicit as `pattern` is with the
       arguments */
    Checked instantiate_explicit(Substitution &substitution, Function pattern,
                                 Function made);
    Checked instantiate_using_enums(Class pattern, Optional<Location> after,
                                    Optional<Location> before);
    /* (out of line, these: instantiations recurse, their frames small) */
    [[gnu::noinline]] Analysed<DataMember>
    declare_instantiated_data_member(Substitution &substitution, Class made,
                                     Declaration member, Type type);
    [[gnu::noinline]] Checked
    instantiate_after_members(Substitution &substitution, Class pattern,
                              Class made);
    [[gnu::noinline]] Analysed<uint32_t>
    instantiate_bit_width(Substitution &substitution, Location at, Name name,
                          Type type, uint32_t width,
                          Optional<ExpressionIndex> dependent);
    [[gnu::noinline]] Checked
    instantiate_unnamed_bit_fields(Substitution &substitution, Class pattern,
                                   Class made, Optional<Declaration> member);
    /* [dcl.align]: `made`, an entity of `type`, aligned as `pattern` */
    Checked instantiate_alignment(Substitution &substitution,
                                  Declaration pattern, Declaration made,
                                  Type type);
    /* [ext:gnu_attributes]: `made` of `type` takes the alignment of the
       typedef-name substituting its type reached */
    Checked substituted_alias(Declaration made, Type type,
                              AliasAlignment alias);

    /* [dcl.fct]/11: a function type may return `returns` */
    Checked returnable(Location at, Type returns);

  private:
    /* [temp.deduct.type]/9: the arguments of the specialization `pattern`
       against `actual`, a trailing `T...` taking the rest as its pack */
    void flatten(Specialization list,
                 ScratchFrame<TemplateArgument> &out) const;
    bool same(const TemplateArgument &a, const TemplateArgument &b) const;
    /* [temp.deduct]/7: a pack's declaration is substituted into though it
       has no element: whether `of`'s parameter `i` is valid with the
       arguments before it */
    Analysed<bool>
    pack_declaration_valid(Template of, uint32_t i,
                           CheckedSpan<const TemplateArgument> earlier,
                           Location at);
    /* [temp.arg.explicit]/3: the parameters of `of`, those `specified` */
    [[nodiscard]] bool
    specified_arguments(Template of,
                        CheckedSpan<const TemplateArgument> specified,
                        ScratchFrame<Deduced> &deduced);
    uint32_t specified_elements(const TemplateArgument &pattern,
                                const ScratchFrame<Deduced> &deduced) const;
    Checked complete_argument(Type parameter, Expression argument);
    Optional<Type> specified_alias_type(Type parameter,
                                        const ScratchFrame<Deduced> &deduced);
    /* deduce_from_argument, the argument's class complete where its bases are
       asked for */
    Analysed<bool> deduce_completing(Type parameter, Expression argument,
                                     ScratchFrame<Deduced> &deduced);
    static TemplateArgument parameter_argument(Type parameter);
    bool deduce_list(CheckedSpan<const TemplateArgument> pattern,
                     CheckedSpan<const TemplateArgument> actual,
                     ScratchFrame<Deduced> &deduced,
                     bool declared_parameters = false);
    TemplateArgument adjusted_parameter(TemplateArgument p,
                                        const TemplateArgument &a);
    Analysed<bool>
    obligations_hold(Template of,
                     CheckedSpan<const TemplateArgument> arguments);
    /* [temp.deduct.call]/10: each argument of a parameter of a
       non-dependent type converts to it: those whose conversion may be
       `user_defined`, or the others */
    Analysed<bool>
    non_dependent_convert(Template of, CheckedSpan<const Expression> arguments,
                          bool user_defined);
    Analysed<bool> may_convert_by_user(Type from, Type to);
    /* [temp.deduct]/5: `deduced` completed from the defaults, then
       substituted into `of`'s declaration (`called_with`: a call's
       arguments) */
    Analysed<Optional<Function>>
    deduced_specialization(Template of, const ScratchFrame<Deduced> &deduced,
                           Optional<SpecializationDeclared> own = {},
                           CheckedSpan<const Expression> called_with = {});
    static Optional<uint64_t>
    given_arguments(const ScratchFrame<Deduced> &deduced,
                    ScratchFrame<TemplateArgument> &given);
    Analysed<Optional<Function>>
    specialization_anew(Template of, const ScratchFrame<Deduced> &deduced,
                        Optional<SpecializationDeclared> own,
                        CheckedSpan<const Expression> called_with);
    /* [temp.inst]/3: the members of `made` declared from `pattern`'s */
    Checked instantiate_class(Substitution &substitution, Class pattern,
                              Class made);
    Checked defined_from(Substitution &substitution, Class pattern, Class made);
    /* instantiation.cpp */
    Checked not_declared_twice(Location at, Name name, Type returns,
                               const FunctionParameters &parameters);
    Analysed<Optional<Type>> member_template_type(Substitution &substitution,
                                                  Type written, Location at,
                                                  const char *what);
    /* [temp.inst]: the definitions of the members of `made`, a local class
       of the instantiation being made */
    Checked define_local_members(Substitution &substitution, Class made);
    Checked define_local_member(Substitution &substitution, Declaration member);
    static Optional<Type> object_of_declaration(Optional<Class> of,
                                                Function pattern);

  public:
    Analysed<bool> expanded(Substitution &substitution, Type pattern,
                            OwnedArray<Type> &types);

  private:
    Checked instantiate_base(Substitution &substitution, Class made,
                             Type pattern, Location where,
                             OwnedArray<Class> &bases);
    Checked instantiate_bases(Substitution &substitution, Class pattern,
                              Class made, OwnedArray<InstantiatedBase> &bases);
    Checked instantiate_members(Substitution &substitution, Class pattern,
                                Class made);
    uint64_t names_waiting(Class pattern);
    uint64_t names_waiting(Class pattern, Class made);
    void keep_default_initializers(Class made);
    Checked member_parameters(Substitution &substitution, Template declared);
    Checked instantiate_member(Substitution &substitution, Class made,
                               Declaration member);
    /* ... each kind of member */
    Checked instantiate_property(Substitution &substitution, Property pattern);
    Checked instantiate_data_member(Substitution &substitution, Class made,
                                    DataMember pattern);
    Checked instantiate_using(Substitution &substitution, Class made,
                              Declaration member);
    Checked instantiate_static_assert(Substitution &substitution,
                                      Declaration member);
    Checked instantiate_static_member(Substitution &substitution,
                                      Variable pattern);
    Checked initialize_static_member(Substitution &substitution,
                                     Variable pattern, Variable declared,
                                     Type type,
                                     Optional<Expression> converted_initializer,
                                     ClosureIndex closures);
    Checked instantiate_member_alias(Substitution &substitution,
                                     Declaration member);
    Checked instantiate_member_function(Substitution &substitution, Class made,
                                        Declaration member);
    Checked instantiate_member_template(Substitution &substitution, Class made,
                                        Declaration member);
    /* what of a specialization is needed, from its pattern */
    enum class Needed : uint8_t {
        Definition,
        ExceptionSpecification,
        Conditions
    };
    Checked instantiate_definition(Function used, Needed needed);
    Checked instantiate_definition(Variable used, Variable pattern);
    Checked instantiation_state(Instantiation state) const;
    Checked instantiate_needed(Substitution &substitution, Function used,
                               Function pattern, Needed needed);
    Checked instantiate_exception(Substitution &substitution, Function used,
                                  Function pattern);
    Analysed<EnableIfIndex>
    substituted_list(Substitution &substitution, EnableIfIndex first,
                     ParameterList named, const OwnedArray<uint32_t> &counts);
    Checked substituted_conditions(Substitution &substitution, Function used,
                                   Function pattern);
    /* `used`'s parameters as `definition` names them (`counts`:
       Substitution::parameter_counts) */
    FunctionParameters named_parameters(Function used, ParameterList definition,
                                        const OwnedArray<uint32_t> &counts);
    /* the variables of the parameters of a `definition`, in `pattern`, are
       now those of the current scope */
    void bind_parameters(Substitution &substitution, ParameterList definition,
                         Scope pattern, const OwnedArray<uint32_t> &counts);
    void bound_given(Variable made, Expression initial);
    Checked initialize_instance(Variable made, Variable pattern,
                                Substitution &substitution, Location at);
    Checked define_specialization(Variable used);
    Checked initialized_late(Variable used, Location at);
    /* [temp.inst]/3, [temp.friend]: the friends declared elsewhere, or those
       a friend declaration of the class first declares */
    enum class Friends : uint8_t { Elsewhere, DeclaredHere };
    Checked instantiate_friends(Substitution &substitution, Class pattern,
                                Class made, Friends which);
    /* [temp.inst]/4: a function's body from its pattern's */
    Checked instantiate_body(Substitution &substitution, Function used,
                             Function pattern);
    Checked substituted_exceptions(Substitution &substitution, Function pattern,
                                   FunctionParameters &named);
    Checked substituted_body(Substitution &substitution, Function used,
                             Function pattern);
    /* [temp.deduct.partial]/3.2: the return type of the conversion function
       template `a` is at least as specialized as `b`'s */
    bool conversion_as_specialized(Template a, Template b);
    bool of_parameter_type(Type declared, const TemplateArgument &value) const;
    Context &context;
    /* the depth of the template whose arguments are deduced */
    uint16_t depth = 0;
    /* [temp.deduct.call]/3: "A forwarding reference is an rvalue reference
       to a cv-unqualified template parameter that does not represent a
       template parameter of a class template (during class template argument
       deduction)": how many of the first parameters are such */
    uint32_t class_parameters = 0;
    /* [temp.deduct.partial]: deducing for partial ordering, where a P
       must match its A */
    bool ordering = false;
    /* ... the partial specialization whose parameters A names */
    Optional<Template> ordered;
    /* [ext:clang_trailing_pack_ordering]: ... which ignored a pack expansion
       of A that P has nothing for ([temp.deduct.type]/9): of two templates
       at least as specialized as each other, the one whose pack alone was
       ignored is the less specialized */
    bool ignored_expansion = false;
    /* [impl.clang], P3310: ... which matched L<T> of a template
       template-parameter with a template-id of further arguments, the
       defaults of the template deduced for L */
    bool took_defaults = false;
    /* [temp.class.spec.match]: deducing a partial specialization's */
    bool matching_partial = false;
    Optional<Location> needed_at;
    /* [temp.class.spec.match]/2: whether `partial` matches `actual`; its
       deduced arguments in `deduced` */
    Analysed<bool> partial_matches(Template of, Template partial,
                                   CheckedSpan<const TemplateArgument> actual,
                                   OwnedArray<TemplateArgument> &deduced);
    /* [temp.class.order]: `a` more specialized than `b` */
    Analysed<bool> more_specialized(Template a, Template b);
    Type ordered_type(Expression named) const;
    Analysed<bool>
    values_of_declared_types(Template partial, Substitution &substitution,
                             const ScratchFrame<Deduced> &found,
                             OwnedArray<TemplateArgument> &deduced);
    bool deduce_through_placeholders(Template partial,
                                     ScratchFrame<Deduced> &found);
    bool ends_beyond(Specialization a, Specialization b);
    /* [temp.class.spec.mfunc]/2: `of`'s partial specializations, added
       to `found` */
    void partial_specializations(Template of, ScratchFrame<Template> &found);
    /* [temp.deduct.call]/2-/4: P against A, of a call's argument */
    bool deduce_from_list(Type parameter, Expression list,
                          ScratchFrame<Deduced> &deduced);
    bool stands_for_class(Type placeholder, Type given) const;
    Optional<bool>
    agrees_with_specified(Expression p, TemplateArgument a,
                          const ScratchFrame<Deduced> &deduced) const;
    /* [temp.arg.explicit]/7: P names a parameter in a deduced context
       that is not specified */
    bool names_undeduced(Type p, const ScratchFrame<Deduced> &deduced) const;
    bool names_parameter(Type p, uint32_t count) const;
    /* ... a function's parameter names specified ones and no other */
    bool names_specified_alone(const TemplateArgument &parameter,
                               const ScratchFrame<Deduced> &deduced) const;
    bool deduce_from_argument(Type parameter, Expression argument,
                              ScratchFrame<Deduced> &deduced);
    /* [temp.deduct.call]/4.3: P against A, a class or a pointer to one, or
       else against its base classes */
    bool deduce_or_base(Type parameter, Type argument,
                        ScratchFrame<Deduced> &deduced);
    void base_matches(Class derived, Specialization pattern,
                      OwnedArray<Class> &found) const;
    bool deduce_parameter(TemplateParameterPosition position,
                          TemplateArgument found,
                          ScratchFrame<Deduced> &deduced);
    bool deduce_value(Expression parameter, TemplateArgument found,
                      bool array_bound, ScratchFrame<Deduced> &deduced);
    bool deduce_specialization(Specialization pattern, Type argument,
                               ScratchFrame<Deduced> &deduced);
    bool deduce_from_overloads(Type parameter, Expression set,
                               ScratchFrame<Deduced> &deduced);
    /* [temp.deduct.type]/8: P against A, their forms matched */
    bool deduce_argument(TemplateArgument p, TemplateArgument a,
                         ScratchFrame<Deduced> &deduced);
    bool deduce_type(Type parameter, Type argument,
                     ScratchFrame<Deduced> &deduced);
    /* ... the forms of P */
    bool deduce_type_parameter(TemplateParameterPosition position,
                               Type parameter, Type argument,
                               ScratchFrame<Deduced> &deduced);
    bool deduce_member_pointer(MemberPointerType member, Type argument,
                               ScratchFrame<Deduced> &deduced);
    bool deduce_array(ArrayType array, Type argument,
                      ScratchFrame<Deduced> &deduced);
    bool deduce_bit_int(Type parameter, Type argument,
                        ScratchFrame<Deduced> &deduced);
    bool deduce_vector(VectorType vector, Type argument,
                       ScratchFrame<Deduced> &deduced);
    bool deduce_function_type(FunctionType function, Type argument,
                              ScratchFrame<Deduced> &deduced);
    bool deduce_parameter_types(FunctionType function, FunctionType a,
                                ScratchFrame<Deduced> &deduced);
};

/* [temp.local]/1: the template `found` names before a <, itself or the
   class template whose injected-class-name it is */
Optional<Template> injected_template(Declaration found);

/* the error of a type a substitution found invalid at `at`: why, where that
   is known, else `otherwise` */
Failed invalid_type(Context &context, Location at, const char *subclause,
                    const char *otherwise);

/* the error of a variable at `at` of incomplete type `type`, in clang's words */
Failed incomplete_variable_type(Context &context, Location at, Type type);

/* whether `d` is a specialization of a class template that has no definition */
bool is_undefined_specialization(Declaration d);

/* [temp.inst]: one instantiation's substitution of `arguments` for the
   parameters of a template of `depth` (an outer template's are kept) */
class Substitution
{
    friend class TemplateRules;

  public:
    /* (`at`: the pattern's place, where what substituting cannot do yet
       is reported) */
    Substitution(Context &context, Location at, uint16_t depth,
                 CheckedSpan<const TemplateArgument> arguments)
        : context(context), instantiating(context.instantiating, true),
          written_in(context, at), point(at), depth(depth), arguments(arguments)
    {
    }
    Substitution(Context &context, Location at, uint16_t depth,
                 Specialization arguments)
        : context(context), instantiating(context.instantiating, true),
          written_in(context, at), point(at), depth(depth), arguments(arguments)
    {
    }
    /* (of no template's own arguments: enclosing() gives those) */
    Substitution(Context &context, Location at)
        : context(context), instantiating(context.instantiating, true),
          written_in(context, at), point(at), depth(UINT16_MAX)
    {
    }
    Substitution(const Substitution &) = delete;
    Substitution &operator=(const Substitution &) = delete;
    /* [temp.deduct]/8: an alias argument the signature leaves out */
    Analysed<bool> obligation_valid(Type obligation);
    /* [temp.inst]/1: a type of the pattern (none: invalid with these
       arguments, [temp.deduct]/8; nothing is reported) */
    Substituted<Type> type(Type pattern);
    /* ... and in `alias` the alignment of a typedef-name `pattern` turns
       out to name ([ext:gnu_attributes]) */
    Substituted<Type> type_keeping(Type pattern, AliasAlignment &alias);
    /* substituting reached a typedef-name of another alignment: kept
       where asked, dropped in a template argument, else refused */
    Checked reached_alias(AliasAlignment alias);
    Optional<AliasAlignment &> keeps_alias;
    bool drops_alias = false;
    /* [dcl.fct]/3: a function's parameters with their types substituted
       (none: one is invalid; nothing is kept) */
    Substituted<FunctionParameters> parameters(Function pattern);
    /* [temp.variadic]/7: how many of a specialization's `total` parameters
       each parameter of its `pattern` gave */
    Checked parameter_counts(ParameterList pattern, uint32_t total,
                             OwnedArray<uint32_t> &counts);
    /* [temp.deduct]/11: a parameter's type substituted and adjusted
       ([dcl.fct]/5); invalid when it is void */
    Substituted<Type> parameter_type(Type pattern);
    Substituted<Type> function_type(FunctionType pattern);
    /* a parameter of the function type being substituted was an array */
    bool array_adjusted = false;
    /* [ext:gnu_vector_size], [ext:clang_ext_vector_type] */
    Substituted<Type> vector_type(VectorType pattern, CvQualifiers cv);
    Substituted<Type> bit_int_type_of(Type pattern, CvQualifiers cv);
    Analysed<Expression> expression(Expression pattern);
    /* ... of an initializer, a default argument or a noexcept-specifier,
       whose constrained aliases' checks are made first
       (Context::initializer_check) */
    Analysed<Expression> initializer(Expression pattern);
    Checked implied_types_valid(Statement pattern, Expression held);
    /* ... a property named left unread (an operand written or
       subscripted) */
    Analysed<Expression> place(Expression pattern);
    void mark_objects(Expression pattern, Expression made);
    Analysed<Statement> statement(Statement pattern);
    /* [temp.constr.constr]: whether `constraint` is satisfied by these
       arguments (requirements.cpp) */
    Analysed<Satisfaction> satisfied(Expression constraint);
    /* ... the notes of why it is not */
    void explain(Expression constraint, const char *because);
    /* [expr.prim.req]/6: whether the requirements of the
       requires-expression `pattern` hold with these arguments */
    Analysed<Satisfaction> requirements(Expression pattern);
    Analysed<WrittenAlias> written_alias(WrittenAlias pattern);
    /* the explicit arguments of a dependent call or overload set,
       substituted and still as written: each template converts its own */
    Analysed<bool>
    substituted_written_arguments(SpecializationIndex written,
                                  ScratchFrame<TemplateArgument> &made);
    /* arguments converted already, not arranged among the parameters: more
       are deduced, or the caller arranges them */
    Analysed<bool>
    substituted_matched_prefix(SpecializationIndex written,
                               ScratchFrame<TemplateArgument> &made);
    /* [temp.dep.type]/9.6: a dependent specialization's arguments,
       substituted (false: one invalid, [temp.deduct]/8), from the
       `from`th on, and arranged among its template's parameters; `named`:
       the template a template template-parameter's argument names, whose
       parameters they are arranged among */
    Analysed<bool> substituted_complete_arguments(
        SpecializationIndex written, ScratchFrame<TemplateArgument> &made,
        uint32_t from = 0, Optional<Template> named = {});
    /* what failed in the declaration-statement last made: initializers
       alone, its variables declared */
    bool only_initializers = false;
    /* the invalid types the block being instantiated has been told of: an
       alias of one is not another */
    OwnedArray<Invalidity> told;
    /* the statement substituted next is the value of a statement expression */
    bool keeps_value = false;
    /* a sizeof... stays as the pattern writes it
       (TemplateRules::alias_as_written) */
    bool keeps_pack_counts = false;
    /* a pack expansion some of whose packs have no argument yet makes
       nothing, `mixed` set, instead of being refused */
    bool partial = false;
    bool mixed = false;
    /* pack_element(): the index was past the pack's end */
    Optional<Invalidity> past_pack;
    /* the member alias template whose type is substituted: the names in it
       are its class's own ([class.access]/4) */
    Optional<Declaration> member_alias;
    /* the alias template whose type is substituted: a deprecated name in it
       is warned of there, not where the alias is named */
    Optional<Location> alias_place;
    /* [ext:gnu_zero_length_array]: an array of no elements may be made, as
       in a member's declaration or a body (else substituting it is a deduction failure,
       clang's) */
    bool empty_arrays = false;
    /* [temp.variadic]/7: the elements of the expansion `written` (false:
       invalid with these arguments) */
    Analysed<bool> expand(TemplateArgument written,
                          ScratchFrame<TemplateArgument> &made,
                          ArgumentMatching matching);
    /* one template-argument that is no expansion */
    Substituted<TemplateArgument>
    substituted_argument(TemplateArgument written, ArgumentMatching matching);
    /* the variable `pattern` declared again, of `type` */
    void named_as(Variable pattern, Variable instance);
    Variable declared_instance(Variable pattern, Type type);
    /* [class.dtor]/15: a variable's definition potentially invokes its
       destructor */
    Checked destroyed(Variable instance);
    /* [temp.inst]: the pattern's declaration `from` (a parameter, a
       variable of its body) is `to` in this instantiation alone; a
       substitution made inside it has bindings of its own, and its end
       leaves these as they were */
    void rename(Declaration from, Declaration to)
    {
        if (renamed(from))
            forget_types();
        bindings.append({.from = from, .to = to});
    }
    /* [temp.variadic]/3: the function parameter pack `from`, whose
       elements pack_element gives next, in order */
    void rename_pack(Declaration from)
    {
        packs.append({.from = from, .first = pack_variables.size()});
        forget_types();
    }
    void pack_element(Declaration to)
    {
        pack_variables.append(to);
        forget_types();
        packs[packs.size() - 1].count++;
    }
    /* [expr.prim.lambda.capture]/17: the captures the pack expansion of
       `pattern`, a capture's initializer, makes: how many (none: it stays
       an expansion), and the value of each */
    Analysed<Optional<uint32_t>> elements_of(Expression pattern);
    Analysed<Expression> element_of(Expression pattern, uint32_t i);
    void rename_bindings(const ScratchFrame<Variable> &from,
                         const ScratchFrame<Variable> &to);
    void record_local(Variable pattern, Variable instance);
    Optional<Variable> enclosing_instance(Variable pattern) const;
    /* what the bodies around the current scope, through lambda-expressions,
       have for `pattern`, a declaration of theirs */
    Optional<Declaration> instance_around(Declaration pattern) const;
    /* ... the last binding of `from`, if one */
    Optional<Declaration> renamed(Declaration from) const;
    /* [temp.variadic]/7: which element of its packs the expansion being
       made is at */
    Optional<uint32_t> at_element() const
    {
        return element;
    }
    /* [temp.dep.type]/1: within a class template's members, the class
       `pattern` (the current instantiation) is the specialization
       `instance`, and its members are the specialization's */
    void current_instantiation(Class pattern, Class instance)
    {
        instances.append({.pattern = pattern, .instance = instance});
        forget_types();
    }
    /* [over.match.class.deduct]/1: of a constructor's declaration outside its
       class template's definition: `pattern` is the simple-template-id
       `named`, and its member classes and enumerations are members of
       that */
    void outside(Class pattern, Type named)
    {
        outside_of = Outside{.pattern = pattern, .named = named};
    }
    /* ... whether another kind of member was named, which is left */
    bool names_member = false;
    /* a class's declarations instantiated: a member named without access and
       constraints not satisfied are errors there, not a candidate left out
       ([temp.deduct]/8) */
    bool diagnoses_failures = false;
    /* what is substituted can only name a class: a qualifier, a base */
    bool names_class = false;
    /* the base a mem-initializer names */
    Optional<Type> subobject_type;
    /* the declaration `from` of the pattern names here */
    Optional<Declaration> declaration(Declaration from);
    /* [temp.mem]/1: `named` is or is in a specialization, for arguments
       that do not depend, of a member template of a current instantiation:
       the instance's specialization becomes current too */
    Checked member_specialization(Declaration named);
    void instantiates_closure(Closure closure);
    Optional<Class> closure_of(Closure pattern) const;
    /* whether an argument is made of another template's parameters */
    bool gives_dependent() const;
    /* the levels of `pattern_levels` that this substitution leaves, and
       those its arguments name (none: what it makes is no pattern) */
    uint32_t levels_left(uint32_t pattern_levels) const;
    /* [dcl.fct.default]/5: the default arguments of `pattern`, those of
       `made`, a pattern of its own */
    Checked own_defaults(Function made, Function pattern);
    /* the levels of templates around what this substitution makes, of which
       its arguments name parameters: a generic lambda's own is after them */
    uint16_t levels_around = 0;
    /* [temp.alias]/2: the parameters of the generic lambda `generic`, made
       again as a pattern among other templates, at the level after those */
    Checked move_parameters(Template generic,
                            OwnedArray<TemplateParameter> &moved);
    /* ... whose instance `made` keeps them and its constraints, all it is
       written with substituted: it is instantiated from no template */
    Checked own_pattern(Template made, Template generic,
                        const OwnedArray<TemplateParameter> &moved);
    /* the enclosing levels as they were, once a lambda-expression is made */
    class EnclosingLevels
    {
      public:
        explicit EnclosingLevels(Substitution &substitution)
            : substitution(substitution), around(substitution.levels_around),
              count(substitution.outers.size())
        {
        }
        ~EnclosingLevels()
        {
            substitution.levels_around = around;
            substitution.outers.truncate(count);
            substitution.forget_types();
        }
        EnclosingLevels(const EnclosingLevels &) = delete;
        EnclosingLevels &operator=(const EnclosingLevels &) = delete;

      private:
        Substitution &substitution;
        uint16_t around;
        size_t count;
    };
    /* a concept-id of arguments that depend on nothing stays one, to be
       compared with another declaration's ([temp.over.link]/6), and is not
       replaced by whether it is satisfied */
    bool keep_concepts = false;
    /* [temp.mem]/1: a member template of a class template's
       specialization: the class's parameters, of depth `outer_depth`,
       replaced by `outer_arguments` too */
    /* the arguments of the class template the member template `of`, named
       in a deduction guide of it, is of (none: none given here) */
    Optional<Specialization> guided_class(Template of) const;
    void enclosing(uint16_t outer_depth, Specialization outer_arguments)
    {
        outers.append({.depth = outer_depth, .arguments = outer_arguments});
        forget_types();
    }
    /* the argument of the parameter at `position` (none: a parameter
       this substitution leaves), a whole pack for a pack */
    Optional<TemplateArgument> whole(TemplateParameterPosition position) const
    {
        if (position.depth == depth)
            if (position.index < arguments.size()) {
                if (position.index < 64 && (invalid_at >> position.index & 1))
                    used_invalid = true;
                return arguments[position.index];
            }
        for (const Level &level : outers)
            if (position.depth == level.depth &&
                position.index < level.arguments.argument_count())
                return level.arguments.argument(position.index);
        return none_value;
    }
    /* ... of a pack, the element the expansion being made is at (none: in
       no expansion) */
    Optional<TemplateArgument>
    argument(TemplateParameterPosition position) const
    {
        Optional<TemplateArgument> found = whole(position);
        if (!found || found->kind != TemplateArgumentKind::Pack)
            return found;
        if (!element)
            return none_value;
        Specialization elements = context.elements(*found);
        if (*element >= elements.argument_count())
            return none_value;
        return elements.argument(*element);
    }

    /* [temp.arg.nontype]: `pattern`, a template-id that is invalid with the
       arguments: the error of the first of its own that is */
    Checked arguments_valid(Type pattern);

  private:
    Substituted<Type> invalid(const Invalidity &why);
    Substituted<Type> unexplained();
    Context &context;
    Restore<bool> instantiating;
    InstantiationUnit written_in;
    /* Types substituted are kept (Context::substituted_types), so that one
       written again in the pattern is not substituted again: by the
       `generation` of this substitution, another once what a type made
       before may name has changed (0: not begun), and by how the type is
       asked for.  Not kept in this object, one of which each nested
       instantiation has on the stack.  A declaration of the body itself
       changes none: what was written before it does not name it.  A class
       completed or a friend declared since may (SubstitutedTypes::
       found_otherwise): none kept before that is used */
    uint64_t generation = 0;
    uint16_t generation_levels = 0;
    void forget_types()
    {
        generation = 0;
    }
    uint32_t how_asked() const;
    /* whether nothing else than those and the pattern makes the type, and
       substituting it notes nothing for the one who asks */
    bool keeps_types() const;
    Substituted<Type> type_anew(Type pattern);
    Location point;
    uint16_t depth;
    SubstitutedArguments arguments;
    /* [temp.constr.normal]/1.4: the arguments of a concept-id in a constraint
       that did not substitute, and whether one was asked for since */
    uint64_t invalid_at = 0;
    mutable bool used_invalid = false;
    /* whether the concept-id `constraint` is satisfied, one of its arguments
       invalid with these (none: they all substitute) */
    Analysed<Optional<Satisfaction>>
    partly_invalid_concept(Expression constraint);
    struct Binding {
        Declaration from, to;
    };
    OwnedArray<Binding> bindings;
    /* (an assignment's right operand, which the value it stores has in it:
       one evaluation, so one expression in the instance too) */
    struct SharedOperand {
        Expression from, to;
    };
    Optional<SharedOperand> shared;
    /* [expr.ref]: the object of the member access being made again, one
       expression as well: a lambda-expression in it has one closure type */
    Optional<SharedOperand> member_object;
    /* [expr.new]: the initializer of the object a new-expression around it
       allocates, which destroys none */
    Optional<Expression> new_initializer;
    /* [ext:clang_vla] each variable bound of the pattern, substituted once,
       so that the types and sizes of one instance share it */
    struct VariableBound {
        ExpressionIndex from;
        Expression to;
        /* whether a variable length array's, and no constant */
        bool run_time = true;
    };
    OwnedArray<VariableBound> variable_bounds;
    Analysed<VariableBound> variable_bound(ExpressionIndex from);
    /* [temp.deduct]/8: ... of an array in a function template's signature
       (none: invalid there) */
    Analysed<Optional<VariableBound>> signature_bound(ExpressionIndex from);
    /* a substituted value-dependent bound: as std::size_t, none when it is
       a constant */
    Analysed<Optional<Expression>> run_time_bound(Expression bound);
    struct PackBinding {
        Declaration from;
        uint32_t first = 0;
        uint32_t count = 0;
    };
    OwnedArray<PackBinding> packs;
    OwnedArray<Declaration> pack_variables{};
    struct Instance {
        Class pattern, instance;
    };
    OwnedArray<Instance> instances;
    struct Outside {
        Class pattern;
        Type named;
    };
    Optional<Outside> outside_of;
    bool within_outside(Declaration named) const;
    void instantiate_outside();
    /* ... when `named` is that class or in it, and it is not done yet */
    void map_outside(Declaration named);
    /* ... and the class is known */
    void known_outside(Declaration named);
    Substituted<Type> type_outside(Declaration named);
    /* the instance of the class or enumeration `pattern`: of a current
       instantiation, of its member at any depth ([temp.dep.type]/9.2), or
       of one declared in the body substituted */
    Optional<Declaration> instance_of(Declaration pattern) const;
    struct Level {
        uint16_t depth;
        Specialization arguments;
    };
    OwnedArray<Level> outers;
    /* [temp.variadic]/7: which element of its packs the expansion being
       made is at (pack-expansion.cpp) */
    Optional<uint32_t> element;
    /* what an expansion makes: itself again (its packs are of parameters
       this substitution leaves), nothing valid (packs of different
       lengths, [temp.deduct]/8), or `count` elements */
    struct Expansion {
        enum class State : uint8_t { Kept, Invalid, Made };
        State state{};
        uint32_t count = 0;
    };
    /* [ext:clang_pack_indexing]: the element `index` names of `named`'s
       packs (none: kept, by the index) */
    struct PackElement {
        Optional<uint32_t> element;
        Expression index;
    };
    Analysed<PackElement> pack_element(const UnexpandedPacks &named,
                                       Expression written);
    Substituted<Type> pack_indexed_type(Type written, CvQualifiers cv);
    Analysed<Expression> pack_indexed(Expression pattern);
    Analysed<Expansion> expansion(const UnexpandedPacks &named);
    Optional<const PackBinding &> variables_of(Declaration pack) const;
    bool element_expands(const UnexpandedPacks &named, uint32_t i) const;
    Analysed<bool> expand_parameter(Type written, ScratchFrame<Type> &made,
                                    bool adjusted = true);
    Substituted<Type> substituted_type(Type pattern, bool parameter);
    /* [basic.scope.param]/1: `named`, when it is a parameter the
       declaration being substituted names after its parameters and that is
       not bound yet, and the others of its region: variables of the types
       these arguments give them */
    Checked bind_declared_parameters(Declaration named);
    Checked expand(Expression written, ScratchFrame<Expression> &made);
    /* [temp.param]/17: `parameter`, of a template instantiated as a member
       (or a lambda's), with the arguments around it: a template
       template-parameter's own parameters, and those an expansion makes */
    Checked instantiate_head(TemplateParameter &parameter);
    Analysed<Template> parameter_template(Template written);

  public:
    /* the one initializer a placeholder is deduced from, of the variable or
       init-capture (`capture`) `name`: an expansion has one element */
    Analysed<Expression> deducing(Expression pattern, Location at, Name name,
                                  bool capture);

  private:
    Checked operand_of_list(Expression operand, ScratchFrame<Expression> &made);
    Analysed<Expression> fold(Expression pattern);
    Analysed<Expression> folded(Expression pattern, FoldOperator operation,
                                Expression left, Expression right);
    Analysed<Expression> pack_count(Expression pattern);
    Analysed<Expression> captured_pack_count(Expression pattern,
                                             SpecializationIndex captured);
    Analysed<Expression> dependent(Expression pattern,
                                   const ScratchFrame<Expression> &operands);
    Analysed<Optional<Expression>>
    still_dependent(Expression pattern,
                    const ScratchFrame<Expression> &operands);
    Analysed<Expression> callee(Expression pattern);
    Analysed<Expression> waiting_callee(Expression target);
    Analysed<Expression> member_of_instance(Expression callee);
    Analysed<LookupResult> found_at_definition(
        Expression callee, Location at,
        Optional<CheckedSpan<const Expression>> called_with = none_value);
    bool waits(Type named) const;
    Failed invalid_arguments(Location at);
    Analysed<Expression> condition(Expression pattern);
    /* (apart from expression(), whose frame each nested instantiation has on
       the stack) */
    [[gnu::noinline]] Analysed<Expression>
    variable_template_id(Expression pattern);
    [[gnu::noinline]] Analysed<Expression>
    requires_expression(Expression pattern);
    /* a requires-expression some requirement of which these arguments leave
       dependent, made again of the substituted parameters and requirements */
    struct RebuiltRequires {
        OwnedArray<Parameter> parameters;
        OwnedArray<Expression> requirements;
        Optional<Scope> scope;
    };
    Analysed<Satisfaction> requirements(Expression pattern,
                                        Optional<RebuiltRequires &> rebuilt);
    Analysed<Satisfaction> requirement(Expression pattern,
                                       Optional<RebuiltRequires &> rebuilt);
    Analysed<Satisfaction>
    type_requirement(Expression pattern, Optional<RebuiltRequires &> rebuilt);
    Analysed<Satisfaction>
    nested_requirement(Expression pattern, Optional<RebuiltRequires &> rebuilt);
    Expression renumbered_constraint(Expression constraint);
    /* whether what is being checked still waits for arguments, and whether a
       constraint may (else one that does cannot be decided) */
    bool requirement_waits = false;
    bool may_wait = false;
    /* why the requirement that fails does is noted */
    bool explains_requirements = false;
    void explain_type(Location at, const Diagnostics::Trapped &why);
    /* the arguments of the template whose constraint is explained */
    Optional<Specialization> explained_with;
    /* the template-id `id` as it is written, with those (a type-constraint's
       after `first`); nothing where they do not say */
    void written_id(DiagnosticText &out, Expression id, Optional<Type> first);
    void explain_requirement(Expression pattern,
                             const Diagnostics::Trapped &why);
    /* a nested-requirement's constraint is being checked */
    bool in_nested_requirement = false;
    /* a requires-expression around this one is being rebuilt */
    bool rebuilds_requires = false;
    [[gnu::noinline]] Analysed<Expression> type_trait(Expression pattern);
    [[gnu::noinline]] Analysed<Satisfaction>
    constrained_defaults(Expression constraint,
                         ScratchFrame<TemplateArgument> &made);
    /* a list's arguments from the `from`th on, in order, none arranged:
       whether each is valid */
    Analysed<bool> each_argument(Specialization of, uint32_t from,
                                 ArgumentMatching matching,
                                 ScratchFrame<TemplateArgument> &made);
    [[gnu::noinline]] SubstitutedByKind of_kind(Expression pattern);
    Analysed<Optional<Expression>> default_argument(Expression call,
                                                    Expression written);
    [[gnu::noinline]] Analysed<Expression>
    of_substituted_operands(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> size_of(Expression pattern);
    [[gnu::noinline]] Analysed<Expression>
    variable_bound_value(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> variable_size(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> bit_cast(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> offset_of(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> assigned_value(Expression pattern);
    [[gnu::noinline]] Analysed<Optional<Expression>> named(Expression pattern);
    Expression constant_named(Expression name);
    [[gnu::noinline]] Analysed<Expression> destroyed(Expression pattern);
    [[gnu::noinline]] Analysed<Expression>
    statement_expression(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> type_identity(Expression pattern);
    Substituted<Type> specialization_type(SpecializationIndex written);
    Substituted<Type> decltype_type(Expression operand, CvQualifiers cv);
    /* [temp.res]/5: the type a DependentName names with these arguments */
    Substituted<Type> member_type(Type written);
    /* [temp.alias]/2, [temp.spec]/4: the type of a class or alias
       template's specialization for `given`, arranged among its
       parameters */
    Substituted<Type> template_type(Template of,
                                    ScratchFrame<TemplateArgument> &given);
    /* [temp.arg.template]/1: what a substituted dependent template
       template-argument names */
    Substituted<TemplateArgument> dependent_template(Type named,
                                                     bool expansion);
    /* a DependentName's qualifier and arguments substituted (none:
       invalid) */
    Substituted<Type> written_name(Type written);
    static bool in_object_class(Type qualifier);
    Analysed<Class> object_class_member(Location at, Expression object,
                                        Name name, bool arrow);
    /* [temp.dep.expr]/3: what a DependentScopeName's name names in the
       substituted qualifier: nothing looked up while it is dependent
       still (`named`) */
    struct ScopedMember {
        Type named;
        Optional<Class> of;
        LookupResult found;
        bool waits = false;
        /* &X::m, which names the member through no object */
        bool address = false;
    };
    Analysed<ScopedMember> scoped_member(Expression pattern, Location at,
                                         bool address = false);
    Analysed<ScopedMember> looked_up_member(ScopedMember member, Location at);
    /* ... its value */
    Analysed<Expression> scoped_value(const ScopedMember &member, Location at);
    /* [temp.arg.explicit]: the functions and templates named, with the
       explicit arguments `arguments`, a list of no template */
    Analysed<Expression> explicit_overload_set(const LookupResult &found,
                                               SpecializationIndex written,
                                               Location at, bool address);
    bool deduces_return() const;
    bool is_bound(Statement pattern, Variable e) const;
    Checked bind(Statement pattern, Variable e);
    Checked block_function(Function pattern);
    Checked block_variable(Variable pattern);

  public:
    struct Deduced {
        Type type;
        Expression initializer;
    };
    Analysed<Deduced> deduced(Variable pattern);
    Type declared_const(Variable pattern, Type type) const;

  private:
    Analysed<LookupResult> unfound_member(Expression callee, Location at);
    Checked declared_too_late(Expression callee,
                              const ScratchFrame<Expression> &arguments,
                              Location at);
    Analysed<Expression>
    scoped_call(Expression callee, Location at,
                const ScratchFrame<Expression> &call_arguments,
                const ScratchFrame<SyntaxElement> &written);
    [[gnu::noinline]] Analysed<Expression> overload_set(Expression pattern);
    [[gnu::noinline]] Analysed<Expression>
    of_operands(Expression pattern, const ScratchFrame<Expression> &substituted,
                bool changed);
    Analysed<Expression> scoped_name(Expression pattern);
    Analysed<Optional<Expression>> scoped_member_address(Location at,
                                                         Expression named);
    Analysed<MemberLookup> dependent_member(Expression pattern);
    /* a substituted expression (none: invalid with these arguments, its
       error trapped, [temp.deduct]/8; of `operand_of`, which finishes
       within the trap) */
    Analysed<Optional<Expression>>
    trapped(Expression pattern, Optional<DecltypeOperand &> operand_of = {});
    Analysed<Statement> declaration_statement(Statement pattern);
    Checked initialized(Variable instance, Expression value);
    Analysed<Expression> dependent_new(Expression pattern);
    Analysed<Optional<Statement>> optional(Optional<Statement> pattern);
    Analysed<Optional<Statement>> substatement(Optional<Statement> pattern,
                                               ScopeEntry entry);
    Analysed<Optional<Expression>> case_constant(Optional<Expression> pattern);
    Analysed<Statement> range_for(Statement pattern);
    Analysed<Optional<Expression>> optional(Optional<Expression> pattern);
};

/* in namespace std, or an entity within it */
bool declared_in_std(Declaration d);

} // namespace cplusplus::sema
