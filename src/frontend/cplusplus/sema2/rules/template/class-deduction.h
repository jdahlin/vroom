/*
 * class-deduction.h: [over.match.class.deduct] Class template argument
 * deduction: the class that a placeholder for a deduced class type
 * ([dcl.type.class.deduct]) stands for, by overload resolution among the
 * guides of the class template it names.
 */
#pragma once

#include "templates.h"

namespace cplusplus::sema2
{

class OverloadResolution;

class ClassDeduction
{
  public:
    explicit ClassDeduction(Context &context) : context(context)
    {
    }
    /* the initialization whose initializer the arguments are of */
    enum class Form : uint8_t {
        Direct,  /* ( expression-list ), or no initializer */
        Copy,    /* = expression */
        List,    /* a braced-init-list */
        CopyList /* = a braced-init-list */
    };
    /* the class that `placeholder`, written at `at`, is deduced as from
       `arguments` (of a list form the one BracedList), with the
       placeholder's cv-qualifiers; `placeholder` itself when it is known at
       instantiation only */
    Analysed<Type> deduced(Type placeholder, Location at,
                           const ScratchFrame<Expression> &arguments,
                           Form form);
    Analysed<Type> deduced(Type placeholder, Location at, Expression argument,
                           Form form);

    /* [temp.dep.type]: which template `of` is, or with which enclosing
       arguments, is known at instantiation only */
    static bool at_instantiation(Template of)
    {
        return of.parameter_position().has_value() || of.scope().is_templated();
    }
    /* whether what `type` is is known at instantiation only: a dependent
       type, or a placeholder for a class of such a template */
    static bool at_instantiation(Type type)
    {
        if (auto of = type.as_deduced_class())
            return at_instantiation(*of);
        return type.is_dependent();
    }

    /* [temp.constr.order]/3, of two guides whose parameters correspond: a
       constructor's by its constraints too */
    bool more_constrained(Template a, Template b);

    /* [over.match.class.deduct]/2, /3: whether the specialization `guide` of
       an alias guide with `arguments` names a specialization the alias's
       arguments are deducible from, and the guide it was made of is viable
       with them */
    /* [impl.clang]: `alias`'s defining-type-id is a template-id of the
       alias template `through`: it has `through`'s guides, none when
       `through` names no class template */
    Checked written_through(Template alias, Template through);
    Analysed<bool>
    alias_guide_holds(const Context::AliasGuide &guide, Template made,
                      CheckedSpan<const TemplateArgument> arguments);

  private:
    /* /2: the class template the alias template `alias` names a
       specialization of (none: it is not of that form) */
    Analysed<Optional<Template>> aliased_class_template(Template alias) const;
    /* the alias's defining-type-id in its own parameters */
    Analysed<Optional<Type>> aliased(Template alias) const;
    /* the arguments `type`, a specialization of `of`, is written with
       (false: it is none) */
    bool arguments_of(Type type, Template of,
                      ScratchFrame<TemplateArgument> &arguments) const;
    Analysed<bool> substituted(Substitution &substitution,
                               CheckedSpan<const TemplateArgument> arguments,
                               ScratchFrame<TemplateArgument> &made);
    /* /3: whether the arguments of `alias` are deducible from `from`, a
       specialization of `of` */
    Analysed<bool> deducible(Template alias, Template of, Type from,
                             Location at);
    /* /2: the guides of `alias`, made from `guides` of `of` */
    Checked alias_guides(Template alias, Template of,
                         const OwnedArray<Context::Guide> &guides,
                         OwnedArray<Context::Guide> &made);
    Checked alias_guide(Template alias, Template of, Context::Guide guide,
                        OwnedArray<Context::Guide> &made);
    /* /2, the steps of alias_guide. f's arguments deduced from the
       defining-type-id's `aliased`, those of f's return type `returned` */
    void deduced_from_alias(Template f,
                            const ScratchFrame<TemplateArgument> &returned,
                            const ScratchFrame<TemplateArgument> &aliased,
                            ScratchFrame<Deduced> &deduced);
    /* the parameters of `alias` that appear in the deductions, or in their
       default template arguments */
    void parameters_named(Template alias, const ScratchFrame<Deduced> &deduced,
                          ScratchFrame<bool> &used);
    /* those as the first parameters of f', of f's depth; `alias_map`: the
       alias's parameters as f' names them */
    Checked take_alias_parameters(Template alias, uint16_t f_depth, Location at,
                                  const ScratchFrame<bool> &used,
                                  ScratchFrame<TemplateArgument> &alias_map,
                                  ScratchFrame<TemplateParameter> &parameters);
    /* f's parameters that were not deduced as the following ones; `map`: f's
       arguments in the parameters of f' (false: one has no meaning there) */
    Analysed<bool>
    take_guide_parameters(Template alias, Template f, Location at,
                          const ScratchFrame<Deduced> &deduced,
                          const ScratchFrame<TemplateArgument> &alias_map,
                          ScratchFrame<TemplateArgument> &map,
                          ScratchFrame<TemplateParameter> &parameters);
    /* the function of f': f's with the arguments `map` (none: the
       substitution fails) */
    Analysed<Optional<Function>>
    alias_guide_function(Template of, Template f, Location at,
                         const ScratchFrame<TemplateArgument> &returned,
                         const ScratchFrame<TemplateArgument> &map);
    /* whether an f' of no parameters is viable */
    Analysed<bool> holds_without_parameters(
        Template alias, Template of, Template f, Location at,
        const ScratchFrame<TemplateArgument> &map, Type returns);
    /* a template parameter as the one at `position` of another
       template-head, its type and default argument substituted */
    Analysed<StoredType> parameter_type(Substitution &substitution, Location at,
                                        StoredType written);
    Checked renumber(Substitution &substitution, Location at,
                     TemplateParameterPosition position,
                     TemplateParameter &parameter);
    Analysed<Optional<Expression>> constraint(Template guide);
    /* [over.match.class.deduct]/1: the guides formed from the constructors
       of `of`, and the copy deduction candidate, made once */
    Checked implicit_guides(Template of, Type written, Class pattern);
    void hypothetical_guides(Template of, Type written, bool no_constructor,
                             OwnedArray<Context::Guide> &guides);
    Checked member_guides(Template of);
    Checked make_guides(Template of, const ScratchFrame<Expression> &elements,
                        Form form, OwnedArray<Context::Guide> &further);
    Checked constructor_guide(Template of, Type written, Class pattern,
                              Declaration constructor);
    Template types_guide(Template of, Type written,
                         const ScratchFrame<Type> &types);
    Checked renumbered(Template of, Location at, Class pattern, Type written,
                       CheckedSpan<const TemplateArgument> before,
                       TemplateParameter &parameter);
    /* /1: the aggregate deduction candidate for `clauses` (none: it is not
       added) */
    Analysed<Optional<Template>>
    aggregate_guide(Template of, Type written, Class pattern,
                    const ScratchFrame<Expression> &clauses, bool braced);
    Optional<Type> designated_element(Class c, Expression clause);
    struct Clauses {
        const ScratchFrame<Expression> &list;
        uint32_t next = 0;
        /* [dcl.init.aggr]/16: braces may be elided in it */
        bool braced = false;
        bool left() const
        {
            return next < list.size();
        }
    };
    Checked class_elements(Class c, Substitution &substitution,
                           Clauses &clauses, ScratchFrame<Type> *types);
    Checked element(Type type, Substitution &substitution, Clauses &clauses,
                    ScratchFrame<Type> *types);
    /* whether `type` is, or is derived from, a specialization of `of` */
    Analysed<bool> of_template(Type type, Template of) const;
    /* [over.match.list]/1.1: whether `guide` is as an initializer-list
       constructor ([dcl.init.list]/2) */
    bool takes_list(Function guide) const;
    /* the guides considered: /4's of one kind of initialization */
    struct Considered {
        bool list_only = false;
        bool converting = false;
    };
    Checked consider(Considered which, const OwnedArray<Context::Guide> &guides,
                     const ScratchFrame<Expression> &arguments,
                     OverloadResolution &resolution);
    Context &context;
};

} // namespace cplusplus::sema2
