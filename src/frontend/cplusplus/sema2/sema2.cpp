/*
 * sema2.cpp: sema2's entry point (sema2.h): a translation unit analysed
 * by the rules (rules/) once parsed, then, when well-formed, lowered
 * (lower/).  The
 * only file that names both.
 */
#include "sema2.h"
#include <stdio.h>
#include "lower/back-end.h"
#include "lower/lowering.h"
#include "rules/class/special-members.h"
#include "rules/declaration/declarations.h"
#include "rules/expression/lambda-escape.h"
#include "rules/template/templates.h"

namespace cplusplus::sema2
{

struct Analysis::State {
    State(const SyntaxTree &tree, TokenStream &tokens, const Parser &parser,
          DiagnosticSink &sink, int errfd, bool statistics)
        : tree(tree), tokens(tokens), parser(parser),
          syntax(tree, tokens, parser), errfd(errfd), statistics(statistics),
          context(tokens, sink), declarations(context)
    {
    }
    const SyntaxTree &tree;
    TokenStream &tokens;
    const Parser &parser;
    /* the tree is complete when the analysis is made: its arrays no
       longer move */
    SyntaxContext syntax;
    int errfd;
    bool statistics;
    Context context;
    DeclarationRules declarations;
};

/* Context::define_function */
static Checked define_function(Context &context, Function function)
{
    return TemplateRules(context).define(function);
}

/* Context::define_initializer */
static Checked define_initializer(Context &context, Variable variable)
{
    return TemplateRules(context).define(variable);
}

Analysis::Analysis(const SyntaxTree &tree, TokenStream &tokens,
                   const Parser &parser, DiagnosticConsumer &diagnostics,
                   DiagnosticSink &sink, int errfd, bool statistics)
    : state(tree, tokens, parser, sink, errfd, statistics)
{
    (*state).context.define_function = define_function;
    (*state).context.define_initializer = define_initializer;
    (*state).context.severities_from(diagnostics);
    (*state).context.after_syntax_errors = diagnostics.error_count != 0;
}

Analysis::~Analysis() = default;

/* [abi:non-trivial-parameters]: the lowering asks how each class is passed.
   One that was not complete where a call, definition or trait asked
   declares its copy members now, once for every path to the lowering */
static void settle_class_passing(Context &context)
{
    SpecialMemberRules special(context);
    /* (declaring one's may name another: the list grows) */
    size_t next = 0;
    while (next < context.unsettled_passing.size()) {
        Class c = context.unsettled_passing[next++];
        if (c.is_defined() && !Declaration(c).is_pattern())
            special.prepare_calls(Type::of_class(c));
    }
}

uint32_t Analysis::finish(Optional<cc::Context &> unit, const char *main_path)
{
    State &s = *state;
    SyntaxScope views(s.syntax);
    Measurement analysis(s.statistics);
    s.context.translation_unit = SyntaxRef(s.tree.root);
    s.declarations.translation_unit(
        syntax::TranslationUnit(SyntaxRef(s.tree.root)));
    for (TokenIndex unread : s.parser.unread_attributes)
        s.context.ill_formed(SyntaxElement::from_token(unread),
                             "ext:gnu_attributes",
                             "'clang::unsafe_buffer_usage' attribute takes no "
                             "arguments");
    LambdaEscapes(s.context).unit();
    analysis.stop();
    if (s.statistics)
        s.context.print_statistics(s.errfd, analysis);
    if (s.context.errors() || !unit)
        return s.context.errors();
    /* [impl.sema2]: the names of a module unit's entities carry its module's
       (clang's W1X in _ZW1X1fv), and it has an initializer of its own */
    if (s.context.module_name()) {
        s.context.not_yet(s.context.translation_unit, "module.unit",
                          "the code of a module unit");
        return s.context.errors();
    }
    settle_class_passing(s.context);
    BackEnd back_end(*unit);
    Lowering lowering(s.context, back_end);
    lowering.translation_unit(main_path);
    if (s.statistics)
        dprintf(s.errfd, "analysis-statistics: constant-visits\t%llu\n",
                static_cast<unsigned long long>(lowering.constant_visits()));
    return s.context.errors();
}

uint32_t Analysis::refusals() const
{
    return (*state).context.refusals();
}

void Analysis::write_claims(Claims wanted, common::Buffer *out)
{
    Context &context = (*state).context;
    if (wanted.declarations) {
        common::buffer_string_append(out, "#cxx-dump declaration-claims\n");
        context.write_declaration_claims(out);
    }
    if (wanted.lookups) {
        common::buffer_string_append(out, "#cxx-dump lookup-claims\n");
        context.write_lookup_claims(out);
        common::buffer_string_append(out, "#cxx-dump declared-places\n");
        context.write_declared_places(out);
    }
    if (wanted.layouts) {
        common::buffer_string_append(out, "#cxx-dump layout-claims\n");
        context.write_layout_claims(out);
    }
}

} // namespace cplusplus::sema2
