/*
 * unexpanded-packs.h: [temp.variadic]/7: "An appearance of a name of a
 * pack that is not expanded is ill-formed": the check each construct makes
 * of what it holds, once it is analysed.
 */
#pragma once

#include "../../context/unexpanded.h"

namespace cplusplus::sema2
{

/* whether a lambda-expression analysed since there were `since` packs named
   in closures, that of `closure` or in it, names one declared around it */
bool names_packs_around(const Context &context, Class closure, uint32_t since);

/* what is reported of a construct at `at`, `what` in clang's words, that
   names `packs` (none: a pack without a name).  In a lambda-expression the
   packs declared outside it are left to the construct it is part of, which
   may expand them ([temp.variadic]/5) */
Checked unexpanded_in(Context &context, const UnexpandedPacks &packs,
                      Location at, const char *what);

/* the packs `captured`, the initializer of a capture without an ellipsis,
   names: the lambda-expression of `closure` is in the pattern of a pack
   expansion of them, or of none */
void left_to_expansion(Context &context, Closure closure, Expression captured);

/* the names of packs in a declaration or statement of its own: what is
   around it asks for no walk because of them, but a lambda-expression, which
   the pack is left to */
class PackNames
{
  public:
    explicit PackNames(Context &context)
        : context(context), before(context.pack_named)
    {
        context.pack_named = false;
    }
    ~PackNames()
    {
        context.pack_named =
            before || (context.lambda_closure && context.pack_named);
    }
    PackNames(const PackNames &) = delete;
    PackNames &operator=(const PackNames &) = delete;

  private:
    Context &context;
    bool before;
};

template <class Pattern>
Checked expanded(Context &context, Pattern pattern, Location at,
                 const char *what)
{
    if (!context.pack_named)
        return done;
    UnexpandedPacks packs;
    unexpanded_packs(context, pattern, packs);
    if (packs.empty() && !is_dedup_pack(context, pattern))
        return done;
    return unexpanded_in(context, packs, at, what);
}

} // namespace cplusplus::sema2
