/*
 * defaulted-comparison.h: [class.compare] Comparisons: the comparison
 * operator functions of a class that are defaulted: what they must be
 * declared as ([class.compare.default]/1), whether they are deleted, and
 * their definitions, made once the class is complete.
 */
#pragma once

#include "../../context/context.h"
#include "../../model/expression.h"
#include "../expression/comparison-category.h"

namespace cplusplus::sema2
{

class ComparisonRules
{
  public:
    ComparisonRules(Context &context, Class of)
        : context(context), at(of.where())
    {
    }
    /* [over.oper]/1, [class.compare.default]/1: ==, <=>, != or a
       relational operator's name */
    static bool is_comparison(Name name);
    /* clang's select_defaulted_comparison_kind */
    static const char *kind_of(Name name);
    /* /1: `function`, defaulted in the class `of` (a member or a friend of
       it), is what a defaulted comparison operator function shall be;
       inline when that is its `first` declaration
       ([dcl.fct.def.default]/3) */
    Checked declared(Function function, Class of, bool first = true);
    /* /5: the == operator functions declared implicitly for the defaulted
       <=> of `of`, whose member-specification ends */
    Checked declare_equality(Class of);
    /* the definitions of the defaulted comparisons of `of`, a complete
       class, or that they are deleted */
    Checked define(Class of);
    /* ... of one defaulted after its first declaration */
    Checked define(Function function, Class of);

  private:
    /* what the comparisons of the subobjects yield so far */
    struct Compared {
        /* the category a <=> returns; auto's, found by a first pass */
        Optional<Class> returns;
        Optional<ComparisonCategory> common;
        /* == : the comparisons joined by && */
        Optional<Expression> equal;
        bool is_deleted = false;
    };
    bool forbids_comparison(Class of);
    Analysed<Optional<Expression>> usable(BinaryOperator op, Expression x,
                                          Expression y, bool as_bool);
    Checked subobjects(ScratchFrame<Statement> &statements, Class of,
                       Expression x, Expression y, Compared &so_far);
    Checked subobject(ScratchFrame<Statement> &statements, Expression x,
                      Expression y, Compared &so_far);
    Statement unless_equal(Compared &so_far);
    Analysed<Optional<Statement>> elements(Expression x, Expression y,
                                           uint64_t bound, Compared &so_far);
    Analysed<Optional<Statement>> three_way_step(Expression x, Expression y,
                                                 Compared &so_far);
    Analysed<Optional<Expression>> synthesized(Expression x, Expression y,
                                               Class returns);
    Analysed<Optional<Expression>> converted(Expression value, Class returns);
    Checked secondary(ScratchFrame<Statement> &statements, Name name,
                      Expression x, Expression y, Compared &so_far);
    Checked finish_three_way(ScratchFrame<Statement> &statements,
                             Class returns);
    Checked definition(Function function, Class of,
                       ScratchFrame<Statement> &statements, Compared &so_far);
    Context &context;
    /* the function being defined */
    Location at;
};

} // namespace cplusplus::sema2
