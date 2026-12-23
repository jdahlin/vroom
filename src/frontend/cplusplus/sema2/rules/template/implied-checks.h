/*
 * implied-checks.h: [temp.names]/7: what the constrained alias templates
 * named in some part of a template require, collected while it is analysed
 * and made requirements of whatever instantiation visits there.
 */
#pragma once

#include "../../context/context.h"
#include "../../context/expression-nodes.h"
#include "../../context/restore.h"

namespace cplusplus::sema2
{

/* the types `list` gets while this lives, dropped again with it */
class ImpliedChecks
{
  public:
    ImpliedChecks(Context &context, OwnedArray<Context::Obliged> &list)
        : context(context), list(list), mark(list.size())
    {
    }
    ImpliedChecks(const ImpliedChecks &) = delete;
    ~ImpliedChecks()
    {
        list.truncate(mark);
    }

    bool empty() const
    {
        return list.size() == mark;
    }

    /* a requires-expression at `at` of them all (its frame is popped with
       it: the caller may append to one of its own after) */
    template <class At> Expression requires_expression(At at)
    {
        ScratchFrame<Expression> requirements(context.scratch);
        require(at, requirements);
        return new (context)
            RequiresNode(at, requirements.span(), context.parameters_start(),
                         context.scope());
    }

    /* each as a requirement at `at`; the caller's list does not keep them */
    template <class At>
    void require(At at, ScratchFrame<Expression> &requirements)
    {
        for (uint32_t i = mark; i < list.size(); i++)
            requirements.append(new (context) RequirementNode(
                at, RequirementNode::Implied{list[i].type}));
        list.truncate(mark);
    }

  private:
    Context &context;
    OwnedArray<Context::Obliged> &list;
    uint32_t mark;
};

/* while an initializer, a default argument or a noexcept-specifier's operand
   is analysed: what its constrained aliases require is checked where it is
   instantiated (Substitution::initializer) */
class InitializerChecks
{
  public:
    explicit InitializerChecks(Context &context)
        : context(context),
          saves(context.saves_checks, context.scope().is_templated()),
          signature(context.collecting_obligations, false),
          checks(context, context.saved_checks)
    {
    }

    bool empty() const
    {
        return checks.empty();
    }

    /* what was analysed since is `value` */
    void keep(Expression value)
    {
        if (checks.empty())
            return;
        Expression held = checks.requires_expression(value.where());
        context.initializer_checks.append(
            {.initializer = value.index(), .held = held.index()});
    }

  private:
    Context &context;
    Restore<bool> saves;
    Restore<bool> signature;
    ImpliedChecks checks;
};

} // namespace cplusplus::sema2
