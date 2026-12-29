/*
 * specializations.h: the specializations of the translation unit as they
 * are published ([temp.spec]/4): found and recorded by template and
 * arguments (storage/specialization-keys.h), and each instantiated
 * entity's lifecycle and explicit declarations moved on.  What is
 * instantiated, and when, is TemplateRules' to decide; reading the state
 * is the model handles' (Function::instantiation, Function::explicitly,
 * Class's alike).
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

class Specializations
{
  public:
    explicit Specializations(Context &context) : context(context)
    {
    }
    /* [temp.spec]/4: the specialization of `of` for `arguments` made
       before, if one was */
    Optional<Specialization>
    find(Template of, CheckedSpan<const TemplateArgument> arguments) const;
    /* ... recorded: `made` is it */
    Specialization add(Template of,
                       CheckedSpan<const TemplateArgument> arguments,
                       Declaration made);
    /* [temp.dep.type]/9.6: the type of `of`'s simple-template-id with
       `arguments`, one of them dependent (a written template-id: never a
       specialization made); its last `defaulted` ones are defaults, not
       written */
    Type written(Template of, CheckedSpan<const TemplateArgument> arguments,
                 uint16_t defaulted = 0);
    /* the class template's specialization or dependent template-id `named` is
       named by a template-id that leaves its last `count` arguments to their
       defaults (Specialization::left_out: the first one's counts) */
    void left_out(Type named, uint16_t count);
    /* [temp.class], [temp.class.spec]: the class template or partial
       specialization whose definition is the class `pattern` */
    Optional<Template> template_of(Class pattern);
    /* [temp.local]/1: the simple-template-id the class `pattern` a class
       template or partial specialization defines is within itself (none:
       `pattern` is another class) */
    Optional<Type> within_itself(Class pattern);
    /* [temp.local]/1: a template-argument that names `parameter` (a pack: of
       its one expansion) */
    TemplateArgument naming(const TemplateParameter &parameter);
    /* [temp.variadic]/3: the pack of `elements` (equal elements are one
       pack) */
    TemplateArgument pack(CheckedSpan<const TemplateArgument> elements);
    /* [temp.param]/8: the template parameter object of the value `values`
       (Variable::parameter_object()), if one was made; `made` is it */
    Optional<Variable> parameter_object(SpecializationIndex values) const;
    void parameter_object(SpecializationIndex values, Variable made);
    /* [temp.constr.atomic]/3: whether the constraints of `of` (a concept,
       or a constrained template) are satisfied by `arguments`, when it
       was asked before: "If, at different points in the program, the
       satisfaction result is different for identical atomic constraints
       and template arguments, the program is ill-formed, no diagnostic
       required." */
    Optional<Satisfaction>
    satisfied(Template of, CheckedSpan<const TemplateArgument> arguments);
    SpecializationIndex satisfied(Template of,
                                  CheckedSpan<const TemplateArgument> arguments,
                                  Satisfaction result);
    /* [temp.inst]: the definition of `f` (a specialization or a member of
       one) or of the class specialization `c` moved to `state` */
    void instantiation(Function f, Instantiation state);
    void instantiation(Class c, Instantiation state);
    void instantiation(Variable v, Instantiation state);
    void instantiation(Enumeration e, Instantiation state);
    /* (of its default member initializer) */
    void instantiation(DataMember member, Instantiation state);
    /* [temp.expl.spec], [temp.explicit]: `f` declared so; an explicit
       instantiation definition or explicit specialization also joins the
       functions defined in the order declared, once */
    void explicitly(Function f, Explicitly declared);
    void explicitly(Class c, Explicitly declared);
    /* [temp.explicit]/11: a member of a class template specialization an
       explicit instantiation declaration names, defined in the template and
       not explicitly instantiated here before */
    void instantiated_elsewhere(Declaration member);
    void explicitly(Variable v, Explicitly declared);

  private:
    void declare_explicitly(Declaration of, Explicitly &kind,
                            Explicitly declared);
    Context &context;
};

} // namespace cplusplus::sema2
