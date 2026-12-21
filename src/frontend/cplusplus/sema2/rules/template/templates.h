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

namespace cplusplus::sema2
{

/* [temp.deduct]/1: the arguments deduced so far for a template's
   parameters, by index (none: not deduced yet) */
struct Deduced {
    TemplateArgument argument;
    bool found = false;
};

class TemplateRules
{
  public:
    explicit TemplateRules(Context &context) : context(context)
    {
    }
    /* [temp.deduct.call]: the specialization of the function template
       `of` a call of `arguments` names, its arguments deduced and
       substituted into its declaration (none: deduction or substitution
       fails, [temp.deduct]/8: not a candidate) */
    Analysed<Optional<Function>>
    call_candidate(Template of, const ScratchFrame<Expression> &arguments);
    /* [temp.inst]/4: a specialization of a function template is defined
       when it is used (odr-used, or needed for a constant): its body
       instantiated, once */
    Checked define(Function used);

  private:
    Context &context;
    /* the depth of the template whose arguments are deduced */
    uint16_t depth = 0;
    /* [temp.deduct.call]/2-/4: P against A, of a call's argument */
    bool deduce_from_argument(Type parameter, Expression argument,
                              ScratchFrame<Deduced> &deduced);
    /* [temp.deduct.type]/8: P against A, their forms matched */
    bool deduce_type(Type parameter, Type argument,
                     ScratchFrame<Deduced> &deduced);
    /* [temp.spec]/4: the specialization for `arguments`, declared (none:
       a type invalid with them, [temp.deduct]/8) */
    Analysed<Optional<Function>>
    function_specialization(Template of,
                            CheckedSpan<const TemplateArgument> arguments);
};

/* [temp.inst]: one instantiation's substitution of `arguments` for the
   parameters of a template of `depth` (an outer template's are kept) */
class Substitution
{
  public:
    Substitution(Context &context, uint16_t depth,
                 CheckedSpan<const TemplateArgument> arguments)
        : context(context), depth(depth), arguments(arguments),
          mark(context.substitution_mark())
    {
    }
    ~Substitution()
    {
        context.release_substitutions(mark);
    }
    Substitution(const Substitution &) = delete;
    Substitution &operator=(const Substitution &) = delete;
    /* [temp.inst]/1: a type of the pattern (none: invalid with these
       arguments, [temp.deduct]/8; nothing is reported) */
    Optional<Type> type(Type pattern);
    Analysed<Expression> expression(Expression pattern);
    Analysed<Statement> statement(Statement pattern);
    /* [temp.inst]: the pattern's declaration `from` is `to` here */
    void rename(Declaration from, Declaration to)
    {
        context.substitute_declaration(from, to);
    }

  private:
    Context &context;
    uint16_t depth;
    CheckedSpan<const TemplateArgument> arguments;
    Context::SubstitutionMark mark;
    Analysed<Expression> dependent(Expression pattern,
                                   CheckedSpan<const Expression> operands);
    Analysed<Expression> condition(Expression pattern);
    Analysed<Statement> declaration_statement(Statement pattern);
    Analysed<Optional<Statement>> optional(Optional<Statement> pattern);
    Analysed<Optional<Expression>> optional(Optional<Expression> pattern);
};

} // namespace cplusplus::sema2
