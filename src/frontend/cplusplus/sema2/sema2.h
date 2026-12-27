/*
 * sema2.h: the C++ semantic rules (doc/PLAN-sema2.md).  They read the
 * parser's syntax tree through the grammar views and answer with their own
 * model.  What it has no rule for yet it refuses, naming the subclause.
 */
#pragma once

#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/syntax.h"
#include "diagnostic-sink.h"

namespace cc
{
struct Unit;
} // namespace cc

namespace cplusplus::sema2
{

/*
 * The hand-off from the parser, in the order the driver calls it:
 *
 *     Parser parser(tokens, tree, names, diagnostics);
 *     parser.translation_unit();
 *     sema2::Analysis analysis(parser, sink, options);
 *     analysis.translation_unit(release); // the rules: what the program means
 *     if (!analysis.errors())
 *         analysis.lower(unit, path);     // the model as code
 *
 * The analysis reads what the parser made (its tree, its tokens, its
 * keyword tables) and changes none of it; the parser asks the analysis
 * nothing and runs on its own lookup (DeclaredNames).  Today the analysis
 * is one traversal after the parse (doc/PLAN-sema2.md, "With the parser").
 * What keeps the other order open, where the parser hands over declarations
 * as it completes them: nothing of the tree is read before a step is
 * called, each step reads the tree as it is then, and what belongs to the
 * end of the translation unit is a step of its own.
 *
 * One hand-over before the end exists (leading_declarations): the
 * declarations parsed so far, with more of the translation unit to parse
 * after them.
 */
class Analysis
{
  public:
    struct Options {
        /* -fcxx-analysis-statistics: the model's sizes and the records made,
           on errfd after the analysis */
        bool statistics = false;
        int errfd = 2;
    };
    /* of what `parser` parses; diagnostics go to the sink as each is made,
       with the severities the parser's diagnostics were given */
    Analysis(const Parser &parser, DiagnosticSink &sink, Options options);
    ~Analysis();
    Analysis(const Analysis &) = delete;
    Analysis &operator=(const Analysis &) = delete;

    /* [basic.link]/1: the declarations parsed so far, in order, while the
       parser has more of the translation unit to read: `parsed` are the
       nodes of the top-level declarations, of a tree without a root yet.
       At most once, before translation_unit; the analysis is at rest when
       it returns.  The specializations these declarations use are defined
       here and not at the unit's end */
    void leading_declarations(const OwnedArray<NodeIndex> &parsed);
    /* what the analysis gives is not what it gives without
       leading_declarations: a definition made there is ill-formed (known
       when it returns), or the translation unit declared since what a call
       in one would have found by argument-dependent lookup (known after
       translation_unit) */
    bool leading_missed() const;
    /* after leading_declarations: the leading declarations are those of
       files the translation unit may not include itself, and `told` is
       called for the file of each one that a declaration analysed from now
       on, or the lowering, depends on, the first time: its path as
       pp::prefix_file_at gives it and the number of the token the
       translation unit's declaration in analysis begins at (UINT32_MAX:
       none is; what waits for the unit's end, and the lowering) */
    void tell_leading_uses(void (*told)(void *context, const char *path,
                                        uint32_t position, bool or_next),
                           void *context);
    /* [basic.link]/1: the parsed translation unit's declarations in order
       (those after the leading ones), then what waits for its end
       ([temp.point]/7's definitions, the uses checked against it).
       `release`: the syntax of each declaration is given back once the
       analysis is past it, for a caller that reads no syntax after the
       analysis */
    void translation_unit(Optional<SyntaxRelease &> release = none_value);
    /* a translation unit analysed without error, as code in the back end's
       unit (lower/); what lowering has no rule for is an error too */
    void lower(cc::Unit &unit, const char *main_path);

    /* the errors so far, the analysis's and the lowering's */
    uint32_t errors() const;
    /* ... of which these are of code there is no rule for yet */
    uint32_t refusals() const;

    /* after translation_unit, with errors or not: the claims -fcxx-dump asks for
       (context/claims.cpp), each part's after a line `#cxx-dump NAME` */
    struct Claims {
        bool declarations = false;
        bool lookups = false;
        bool layouts = false;
    };
    void write_claims(Claims wanted, common::Buffer *out);

  private:
    struct State;
    OwnedObject<State> state;
};

} // namespace cplusplus::sema2
