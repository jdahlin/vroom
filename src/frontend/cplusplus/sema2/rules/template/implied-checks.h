/*
 * implied-checks.h: [temp.names]/7: what the constrained alias templates
 * named in some part of a template require, collected while it is analysed
 * and made requirements of whatever instantiation visits there.
 */
#pragma once

#include "../../context/context.h"
#include "../../context/expression-nodes.h"
#include "../../context/restore.h"
#include "../../context/statement-nodes.h"
#include "../../context/unexpanded.h"

#include <array>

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

    /* [dcl.typedef]/6: the redeclared typedef-names, each a condition of its
       own: that its types are one */
    template <class At>
    void take_redeclared(At at, ScratchFrame<Statement> &conditions)
    {
        uint32_t kept = mark;
        for (uint32_t i = mark; i < list.size(); i++) {
            if (!list[i].redeclares) {
                list[kept++] = list[i];
                continue;
            }
            std::array types{list[i].type, *list[i].redeclares};
            Expression same = new (context) TypeTraitExpression(
                at, Type::fundamental(FundamentalType::Bool), 0,
                TypeTraitKind::IsSame, {types.data(), types.size()});
            conditions.append(new (context) StaticAssertNode(at, same, 0));
        }
        list.truncate(kept);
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
        for (uint32_t i = mark; i < list.size(); i++) {
            Type type = list[i].type;
            if (list[i].expanded)
                type = context.pack_expansion(type);
            requirements.append(new (context) RequirementNode(
                at, RequirementNode::Implied{type}));
        }
        list.truncate(mark);
    }

  private:
    Context &context;
    OwnedArray<Context::Obliged> &list;
    uint32_t mark;
};

/* what the patterns of a list oblige, each once for an element it is expanded
   to ([temp.variadic]/5) */
class ExpansionChecks
{
  public:
    explicit ExpansionChecks(Context &context) : context(context)
    {
        begin();
    }
    ExpansionChecks(const ExpansionChecks &) = delete;

    /* the next element of the list is analysed */
    void begin()
    {
        obliged = context.obligations.size();
        saved = context.saved_checks.size();
    }

    /* it is `pattern`, expanded at `at` */
    template <class Pattern> void expanded(SyntaxElement at, Pattern pattern)
    {
        if (context.obligations.size() == obliged &&
            context.saved_checks.size() == saved)
            return;
        UnexpandedPacks packs;
        unexpanded_packs(context, pattern, packs);
        each(at, context.obligations, obliged, packs);
        each(at, context.saved_checks, saved, packs);
    }

  private:
    void each(SyntaxElement at, OwnedArray<Context::Obliged> &list,
              uint32_t first, const UnexpandedPacks &packs);
    Optional<Type> repeated(SyntaxElement at, Type type,
                            const UnexpandedPacks &packs);

    Context &context;
    uint32_t obliged = 0;
    uint32_t saved = 0;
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
        context.record_initializer_check(value, held);
    }

  private:
    Context &context;
    Restore<bool> saves;
    Restore<bool> signature;
    ImpliedChecks checks;
};

} // namespace cplusplus::sema2
