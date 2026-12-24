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
    Checked define(Function function, Class of);
    /* ... of one defaulted after its first declaration, by `definition`:
       itself, or the member of a class template it is instantiated from */
    Checked define_after_declaration(Function function, Class of,
                                     Function definition);

    /* `function` is used, or its exception specification is needed, by
       what is at `by`: the errors of a defaulted comparison's definition */
    static void needed(Context &context, Function function, Location by);

  private:
    /* what the comparisons of the subobjects yield so far */
    struct Compared {
        /* the type a <=> returns; auto's, found by a first pass */
        Optional<Type> returns;
        Optional<ComparisonCategory> common;
        /* == : the comparisons joined by && */
        Optional<Expression> equal;
        bool is_deleted = false;
        /* neither deleted nor well-formed: its use's error */
        bool is_ill_formed = false;
    };
    Checked implicit_virtual(Function made, Function from, Class of);
    Checked declared_before(Function function);
    Checked compared(Function function, Class of,
                     ScratchFrame<Statement> &statements, Expression x,
                     Expression y, Compared &so_far);
    Checked compared_subobjects(Function function, Class of,
                                ScratchFrame<Statement> &statements,
                                Expression x, Expression y, Compared &so_far);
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
    bool undeduced(Expression x);
    Analysed<Optional<Statement>> three_way_step(Expression x, Expression y,
                                                 Compared &so_far);
    Analysed<Optional<Expression>> synthesized(Expression x, Expression y,
                                               Type type);
    Analysed<Optional<Expression>> converted(Expression value, Type returns);
    Checked secondary(ScratchFrame<Statement> &statements, Name name,
                      Expression x, Expression y, Compared &so_far);
    Checked finish_three_way(ScratchFrame<Statement> &statements, Type returns);
    Checked definition(Function function, Class of,
                       ScratchFrame<Statement> &statements, Compared &so_far);
    Context &context;
    /* the function being defined */
    Location at;
    /* where it is defaulted, when not by its first declaration */
    Optional<Location> defined_at;
    /* the errors of the definition are reported, not kept for its use */
    bool errors_now = false;
};

} // namespace cplusplus::sema2
