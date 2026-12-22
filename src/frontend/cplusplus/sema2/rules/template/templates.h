/*
 * templates.h: the rules of [temp] that make specializations: argument
 * deduction ([temp.deduct]), substitution ([temp.inst], over the
 * pattern's sema nodes) and instantiation (doc/PLAN-sema2.md TS4, TS5).
 *
 * A template is analysed once into its pattern: a declaration whose
 * types and expressions may be dependent ([temp.dep]).  A specialization
 * is made by substituting its arguments for the parameters in the
 * pattern: each dependent node is rebuilt by the rule that built it, on
 * the substituted operands; a node that does not depend is copied (its
 * local names renamed to the instantiation's).
 *
 * Ported from sema1's knowledge (sema/template/argument-deduction.cpp,
 * sema/instantiation.cpp); no code of it.
 */
#pragma once

#include "../../context/context.h"
#include "../expression/expressions.h"

namespace cplusplus::sema2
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
    /* [temp.arg.explicit]/6: specified, not deduced: an argument is
       converted to its parameter's type ([temp.deduct.call]/4) */
    bool explicit_ = false;
};

/* [temp.constr.atomic]/3: each atomic constraint of `e` whose type no
   argument decides is bool (constraints.cpp) */
Checked atomic_constraints_bool(Context &context, Expression e);

/* [temp.over.link]/7: what two function templates of one name compare,
   besides their heads' parameters */
struct FunctionSignature {
    Type returns;
    ParameterList parameters;
    TemplateConstraints constraints;
};

class TemplateRules
{
    friend struct PartialOrder;
    friend class LambdaRules;

  public:
    explicit TemplateRules(Context &context) : context(context)
    {
    }
    /* [temp.deduct.call]: the specialization of the function template
       `of` a call of `arguments` names, its arguments deduced and
       substituted into its declaration (none: deduction or substitution
       fails, [temp.deduct]/8: not a candidate) */
    Analysed<Optional<Function>>
    call_candidate(Template of, const ScratchFrame<Expression> &arguments,
                   CheckedSpan<const TemplateArgument> specified = {});
    /* [temp.deduct.conv]: the specialization of the conversion function
       template `of` that converts to `to` */
    Analysed<Optional<Function>> conversion_candidate(Template of, Type to);
    /* [temp.deduct.partial]/3.2: `a` is more specialized than `b`, two
       conversion function templates, compared by their return types */
    bool more_specialized_conversion(Template a, Template b);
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
       [over.over]) */
    Analysed<Optional<Function>>
    addressed_specialization(Template of, Optional<FunctionType> target,
                             CheckedSpan<const TemplateArgument> specified);
    /* [temp.inst]/4: a specialization of a function template is defined
       when it is used (odr-used, or needed for a constant): its body
       instantiated, once */
    Checked define(Function used);
    /* [temp.inst]/11: the destructors and virtual functions of the class template
       specializations the program makes objects of */
    void define_constructed_members();
    /* [temp.inst]/3: a static data member of a class template
       specialization likewise: its initializer instantiated, and the
       bound its type has from it */
    Checked define(Variable used);
    /* a variable's name in an expression: [temp.inst]/3, its definition is
       instantiated when it is used so as to require it (odr-used, a
       constant's, or for the bound of its type) */
    Checked variable_named(Variable named);
    /* [temp.inst]/4: a function chosen or named in an unevaluated operand
       has its definition instantiated only where that matters: its return
       type is deduced, or it is constexpr (a constant expression in the
       operand may call it) */
    Checked function_named(Function named);
    /* [temp.point]/7: the uses that waited for a definition later in the
       translation unit, at its end */
    void define_awaited();
    /* [except.spec]/13, [temp.inst]/15: the exception specification of
       `used` is needed: a specialization's is instantiated, once */
    Checked exception_needed(Function used);
    /* [temp.spec]/4, [temp.inst]/2: the specialization of the class
       template `of` for `arguments`, its definition instantiated */
    Analysed<Class>
    class_specialization(Template of,
                         CheckedSpan<const TemplateArgument> arguments,
                         Location at);
    /* [temp.names]/8: whether the concept `concept_` is satisfied by
       `arguments` */
    Analysed<bool>
    concept_satisfied(Template concept_,
                      CheckedSpan<const TemplateArgument> arguments,
                      Location at);
    /* [temp.names]/7: "the associated constraints ([temp.constr.decl])
       of the constrained template shall be satisfied
       ([temp.constr.constr])", of a non-function template's
       simple-template-id with non-dependent arguments (`arguments` in
       storage the evaluation cannot move: not a scratch frame) */
    Checked constraints_hold(Template of,
                             CheckedSpan<const TemplateArgument> arguments,
                             Location at);
    /* [temp.constr.constr]: whether `constraint`, of the template
       `of`, is satisfied by `arguments` */
    Analysed<bool>
    constraint_satisfied(Expression constraint, Template of,
                         CheckedSpan<const TemplateArgument> arguments,
                         Location at);
    /* [temp.inst]/7: the specialization of the variable template `of` */
    Analysed<Variable>
    variable_specialization(Template of,
                            CheckedSpan<const TemplateArgument> arguments,
                            Location at);
    /* [temp.spec]/4: the specialization for `arguments`, declared (none:
       a type invalid with them, [temp.deduct]/8) */
    Analysed<Optional<Function>>
    function_specialization(Template of,
                            CheckedSpan<const TemplateArgument> arguments,
                            Optional<SpecializationDeclared> own = {});
    /* [temp.inst]/2: a class template specialization's definition, made
       where the program needs the class complete: of `type`'s class (or
       its arrays' element's; which classes a conversion inspects is
       ConversionSequenceRules::complete_inspected's to decide) */
    Checked complete(Type type);
    Checked complete(Class c);

    /* [temp.param]/12, [temp.deduct]/5: `of`'s parameter `i`'s default
       argument with `earlier`, the arguments before it, substituted into
       it (none: no default; a failure: invalid with them) */
    Analysed<Optional<TemplateArgument>>
    default_argument(Template of, uint32_t i,
                     CheckedSpan<const TemplateArgument> earlier);
    /* [temp.inst]/2: a default argument `pattern` of `used`, a
       specialization's or a class specialization's member's, substituted
       where a call uses it */
    Analysed<Expression> function_default_argument(Function used,
                                                   Expression pattern);
    /* [temp.dep.type]/1, /9.6: `of`'s simple-template-id with dependent
       `arguments`: the current instantiation when they are its own
       parameters in order, else a dependent type */
    Type dependent_class(Template of,
                         CheckedSpan<const TemplateArgument> arguments);
    /* [temp.dep.type]/1, [temp.class.spec]/8.3: `arguments` are the
       `count` parameters of `depth` themselves, in order */
    bool own_arguments(uint16_t of_depth, uint32_t count,
                       CheckedSpan<const TemplateArgument> arguments) const;
    /* [temp.func.order]: `a` at least as specialized as `b`, for a call
       of `count` arguments */
    bool type_as_specialized(Type argument, Type p,
                             ScratchFrame<Deduced> &deduced);
    bool at_least_as_specialized(Template a, Template b, uint32_t count,
                                 bool reversed = false);
    /* [temp.func.order]/3: the types ordering compares, a member's object
       parameter first when `with_object` */
    void ordered_parameters(Template of, bool with_object, bool reversed,
                            ScratchFrame<Type> &types);
    /* [temp.over.link]/5 (equivalence.cpp) */
    Equivalence equivalent(Type a, Type b);
    Equivalence equivalent(Expression a, Expression b);
    /* [temp.over.link]/7: two function templates */
    Equivalence equivalent(Template a, Template b);
    /* [temp.over.link]/6-/7, of a function template's signature, a
       declaration's or one being declared */
    Equivalence equivalent(const FunctionSignature &a,
                           const FunctionSignature &b);
    Equivalence equivalent(const TemplateConstraints &a,
                           const TemplateConstraints &b);
    Equivalence equivalent(Optional<Expression> a, Optional<Expression> b);
    Equivalence equivalent(TemplateArgument a, TemplateArgument b);
    /* [temp.over.link]/6: two template parameter lists */
    bool equivalent_parameters(Template a, Template b);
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

    /* [temp.mem]/1: `of` a member template of a class template's
       specialization, or of its member class: the class's arguments, and
       those of the ones around it, added to `substitution` (false: of no
       such class) */
    bool enclose(Template of, Substitution &substitution);
    /* ... of a closure type in a template's instantiation: the arguments of
       the templates it is in, and its captures (closure-type.cpp) */
    bool enclose(Closure closure, Substitution &substitution);
    /* ... the arguments `made`, a class template specialization or a
       member class of one, was instantiated with */
    bool enclose(Class made, Substitution &substitution);
    bool enclose_local(Class made, Substitution &substitution);
    /* [class.local]: the class of an instantiation's body made from
       `pattern`, one of its template's */
    Analysed<Class> local_class(Substitution &substitution, Class pattern);

    /* [dcl.fct.spec]/4: `made` is explicit as `pattern` is with the
       arguments */
    Checked instantiate_explicit(Substitution &substitution, Function pattern,
                                 Function made);
    /* [dcl.align]: `made`, an entity of `type`, aligned as `pattern` */
    Checked instantiate_alignment(Substitution &substitution,
                                  Declaration pattern, Declaration made,
                                  Type type);

  private:
    Equivalence equivalent_operands(Expression a, Expression b);
    /* [temp.deduct.type]/9: the arguments of the specialization `pattern`
       against `actual`, a trailing `T...` taking the rest as its pack */
    bool deduce_list(Specialization pattern,
                     CheckedSpan<const TemplateArgument> actual,
                     ScratchFrame<Deduced> &deduced);
    /* a default template-argument invalid with the ones deduced is no
       error, but a failed deduction */
    bool deducing = false;
    /* the elements of the pack deduced, once it has been */
    OwnedArray<TemplateArgument> pack;
    bool pack_deduced = false;
    Analysed<bool>
    obligations_hold(Template of, const ScratchFrame<Deduced> &deduced,
                     CheckedSpan<const TemplateArgument> arguments);
    /* [temp.deduct]/5: `deduced` completed from the defaults, then
       substituted into `of`'s declaration */
    Analysed<Optional<Function>>
    deduced_specialization(Template of, const ScratchFrame<Deduced> &deduced,
                           Optional<SpecializationDeclared> own = {});
    /* [temp.inst]/3: the members of `made` declared from `pattern`'s */
    Checked instantiate_class(Substitution &substitution, Class pattern,
                              Class made);
    Checked defined_from(Substitution &substitution, Class pattern, Class made);
    /* [temp.inst]: the definitions of the members of `made`, a local class
       of the instantiation being made */
    Checked define_local_members(Substitution &substitution, Class made);
    Checked instantiate_member(Substitution &substitution, Class made,
                               Declaration member);
    /* [class.mem]/10: the default member initializers of `members`, a class,
       and of the anonymous unions in it */
    Checked instantiate_initializers(Substitution &substitution, Class members);
    /* what of a specialization is needed, from its pattern */
    enum class Needed : uint8_t { Definition, ExceptionSpecification };
    Checked instantiate_definition(Function used, Needed needed);
    Checked instantiate_definition(Variable used, Variable pattern);
    Checked instantiation_state(Instantiation state) const;
    Checked instantiate_needed(Substitution &substitution, Function used,
                               Function pattern, Needed needed);
    Checked instantiate_exception(Substitution &substitution, Function used,
                                  Function pattern);
    void bind_parameters(Substitution &substitution, Scope pattern);
    /* [temp.inst]/3, [temp.friend] */
    Checked instantiate_friends(Substitution &substitution, Class pattern,
                                Class made);
    /* [temp.inst]/4: a function's body from its pattern's */
    Checked instantiate_body(Substitution &substitution, Function used,
                             Function pattern);
    Checked substituted_body(Substitution &substitution, Function used,
                             Function pattern);
    /* [temp.deduct.partial]/3.2: the return type of the conversion function
       template `a` is at least as specialized as `b`'s */
    bool conversion_as_specialized(Template a, Template b);
    Context &context;
    /* the depth of the template whose arguments are deduced */
    uint16_t depth = 0;
    /* [temp.deduct.partial]: deducing for partial ordering, where a P
       must match its A */
    bool ordering = false;
    /* [temp.class.spec.match]/2: whether `partial` matches `actual`,
       substituted to `target`; its deduced arguments in `deduced` (`of`:
       the member template of a class template specialization it is matched
       for, if one, [temp.class.spec.mfunc]) */
    Analysed<bool> partial_matches(Template partial, Optional<Template> of,
                                   CheckedSpan<const TemplateArgument> actual,
                                   Type target,
                                   OwnedArray<TemplateArgument> &deduced);
    /* [temp.class.order]: `a` more specialized than `b` */
    Analysed<bool> more_specialized(Template a, Template b);
    /* [temp.class.spec.match]/1: the partial specialization `made` is
       instantiated from (none: the primary), its deduced arguments */
    Analysed<Optional<Template>>
    instantiated_from(Template of, Class made,
                      CheckedSpan<const TemplateArgument> arguments,
                      OwnedArray<TemplateArgument> &deduced);
    /* [temp.deduct.call]/2-/4: P against A, of a call's argument */
    bool deduce_from_list(Type parameter, Expression list,
                          ScratchFrame<Deduced> &deduced);
    bool deduce_bound(ArrayType array, Type argument,
                      ScratchFrame<Deduced> &deduced);
    bool deduce_count(Expression bound, uint32_t count,
                      ScratchFrame<Deduced> &deduced);
    bool participates(Type parameter, const ScratchFrame<Deduced> &deduced);
    /* [temp.deduct.type]/10: a parameter type of a function type */
    bool deduce_parameter(Type parameter, Type argument,
                          ScratchFrame<Deduced> &deduced);
    bool deduce_from_argument(Type parameter, Expression argument,
                              ScratchFrame<Deduced> &deduced);
    bool deduce_from_overloads(Type parameter, Expression set,
                               ScratchFrame<Deduced> &deduced);
    /* [temp.deduct.type]/8: P against A, their forms matched */
    bool deduce_argument(TemplateArgument p, TemplateArgument a,
                         ScratchFrame<Deduced> &deduced);
    bool deduce_type(Type parameter, Type argument,
                     ScratchFrame<Deduced> &deduced);
};

/* [temp.local]/1: the template `found` names before a <, itself or the
   class template whose injected-class-name it is */
Optional<Template> injected_template(Declaration found);

/* [temp.inst]: one instantiation's substitution of `arguments` for the
   parameters of a template of `depth` (an outer template's are kept) */
class Substitution
{
  public:
    /* (`at`: the pattern's place, where what substituting cannot do yet
       is reported) */
    Substitution(Context &context, Location at, uint16_t depth,
                 CheckedSpan<const TemplateArgument> arguments)
        : context(context), instantiating(context.instantiating, true),
          point(at), depth(depth), arguments(arguments)
    {
    }
    Substitution(Context &context, Location at, uint16_t depth,
                 Specialization arguments)
        : context(context), instantiating(context.instantiating, true),
          point(at), depth(depth), arguments(arguments)
    {
    }
    /* (of no arguments of its own: a member of a class template
       specialization, whose arguments enclose adds) */
    Substitution(Context &context, Location at)
        : context(context), instantiating(context.instantiating, true),
          point(at), depth(UINT16_MAX)
    {
    }
    Substitution(const Substitution &) = delete;
    Substitution &operator=(const Substitution &) = delete;
    /* [temp.inst]/1: a type of the pattern (none: invalid with these
       arguments, [temp.deduct]/8; nothing is reported) */
    Substituted<Type> type(Type pattern);
    /* [dcl.fct]/3: a function's parameters with their types substituted
       (none: one is invalid; nothing is kept) */
    Substituted<FunctionParameters> parameters(Function pattern);
    /* [temp.deduct]/11: a parameter's type substituted and adjusted
       ([dcl.fct]/5); invalid when it is void */
    Substituted<Type> parameter_type(Type pattern);
    Substituted<Type> function_type(FunctionType pattern);
    /* [ext:gnu_vector_size], [ext:clang_ext_vector_type] */
    Substituted<Type> vector_type(VectorType pattern, CvQualifiers cv);
    Analysed<Expression> expression(Expression pattern);
    Analysed<Statement> statement(Statement pattern);
    /* [temp.constr.constr]: whether `constraint` is satisfied by these
       arguments (requirements.cpp) */
    Analysed<bool> satisfied(Expression constraint);
    /* [expr.prim.req]/6: whether the requirements of the
       requires-expression `pattern` hold with these arguments */
    Analysed<bool> requirements(Expression pattern);
    /* [temp.dep.type]/9.6: a dependent specialization's arguments,
       substituted (false: one invalid, [temp.deduct]/8) */
    Analysed<bool> substituted_arguments(SpecializationIndex written,
                                         ScratchFrame<TemplateArgument> &made,
                                         uint32_t from = 0);
    /* [temp.inst]: the pattern's declaration `from` (a parameter, a
       variable of its body) is `to` in this instantiation alone; a
       substitution made inside it has bindings of its own, and its end
       leaves these as they were */
    void rename(Declaration from, Declaration to)
    {
        bindings.append({.from = from, .to = to});
    }
    /* ... the last binding of `from`, if one */
    Optional<Declaration> renamed(Declaration from) const;
    /* [temp.dep.type]/1: within a class template's members, the class
       `pattern` (the current instantiation) is the specialization
       `instance`, and its members are the specialization's */
    void current_instantiation(Class pattern, Class instance)
    {
        currents.append({.from = pattern, .to = instance});
    }
    /* the declaration `from` of the pattern names here */
    Optional<Declaration> declaration(Declaration from);
    /* [temp.mem]/1: `named` is or is in a specialization, for arguments
       that do not depend, of a member template of a current instantiation:
       the instance's specialization becomes current too */
    Checked member_specialization(Declaration named);
    /* [temp.mem]/1: a member template of a class template's
       specialization: the class's parameters, of depth `outer_depth`,
       replaced by `outer_arguments` too */
    void enclosing(uint16_t outer_depth,
                   CheckedSpan<const TemplateArgument> outer_arguments)
    {
        uint32_t first = outers.size();
        for (TemplateArgument argument : outer_arguments)
            outers.append(argument);
        levels.append({.depth = outer_depth,
                       .first = first,
                       .count = outer_arguments.size()});
    }
    /* the argument of the parameter at `position` (none: a parameter
       this substitution leaves) */
    Optional<TemplateArgument>
    argument(TemplateParameterPosition position) const
    {
        /* (past the end: an empty pack's) */
        if (position.depth == depth && position.index < arguments.size())
            return arguments[position.index];
        for (Level level : levels)
            if (position.depth == level.depth && position.index < level.count)
                return outers[level.first + position.index];
        return none_value;
    }
    /* [temp.variadic]/7: the arguments of the pack at `position` appended
       to `made` (false: a pack this substitution leaves) */
    bool expand(TemplateParameterPosition position,
                ScratchFrame<TemplateArgument> &made) const
    {
        if (position.depth == depth) {
            for (uint32_t i = position.index; i < arguments.size(); i++)
                made.append(arguments[i]);
            return true;
        }
        for (Level level : levels) {
            if (position.depth != level.depth)
                continue;
            for (uint32_t i = position.index; i < level.count; i++)
                made.append(outers[level.first + i]);
            return true;
        }
        return false;
    }

  private:
    Context &context;
    Restore<bool> instantiating;
    Location point;
    uint16_t depth;
    SubstitutedArguments arguments;
    struct Binding {
        Declaration from, to;
    };
    OwnedArray<Binding> bindings;
    /* (a member class template's: its own and its enclosing classes'; and
       the closure types of the lambda-expressions in its body) */
    struct Current {
        Class from, to;
    };
    OwnedArray<Current> currents;
    /* (an assignment's right operand, which the value it stores has in it:
       one evaluation, so one expression in the instance too) */
    struct SharedOperand {
        Expression from, to;
    };
    Optional<SharedOperand> shared;
    /* (the enclosing templates' arguments, one after another) */
    struct Level {
        uint16_t depth;
        uint32_t first, count;
    };
    OwnedArray<Level> levels;
    OwnedArray<TemplateArgument> outers;
    /* the instance of the class or enumeration `pattern`: of a current
       instantiation, of its member at any depth ([temp.dep.type]/9.2), or
       of one declared in the body substituted */
    Optional<Declaration> instance_of(Declaration pattern) const;
    Analysed<Expression> dependent(Expression pattern,
                                   const ScratchFrame<Expression> &operands);
    Analysed<Expression> condition(Expression pattern);
    /* (apart from expression(), whose frame each nested instantiation has on
       the stack) */
    [[gnu::noinline]] Analysed<Expression>
    variable_template_id(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> type_trait(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> size_of(Expression pattern);
    [[gnu::noinline]] Analysed<Expression>
    statement_expression(Expression pattern);
    [[gnu::noinline]] Analysed<Expression> type_identity(Expression pattern);
    Substituted<Type> specialization_type(SpecializationIndex written);
    Substituted<Type> member_type(Type qualifier, Name name);
    Analysed<Expression> member_call(Expression callee, Class pattern,
                                     const ScratchFrame<Expression> &operands);
    bool deduces_return() const;
    bool is_bound(Statement pattern, Variable e) const;
    Checked bind(Statement pattern, Variable e);

  public:
    struct Deduced {
        Type type;
        Expression initializer;
    };
    Analysed<Deduced> deduced(Variable pattern);

  private:
    Analysed<Expression> scoped_call(Expression callee, Location at,
                                     const ScratchFrame<Expression> &operands);
    Analysed<Expression> scoped_name(Expression pattern);
    Analysed<Optional<Expression>> scoped_member_address(Location at,
                                                         Expression named);
    Analysed<MemberLookup> dependent_member(Expression pattern);
    Analysed<bool> requirement(Expression pattern);
    /* a substituted expression (none: invalid with these arguments, its
       error trapped, [temp.deduct]/8) */
    Analysed<Optional<Expression>> trapped(Expression pattern);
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

} // namespace cplusplus::sema2
